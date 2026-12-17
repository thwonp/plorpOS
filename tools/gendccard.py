#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/DC.png, the classic card for the Dreamcast shelf
(plorpos-0spp.11; redrawn plorpos-202 card refresh).

The set's measurements (640x820, card stock (28,31,42), a 12px accent rule at
y=587, the label's baseline at y=727) and one flat mark, no strokes: the
Dreamcast pad in its pale grey body (D9DCDB, from the owner's reference photo),
the VMU bay at the top centre, the analog stick top left, the d-pad under it,
Start at the bottom centre between the two prongs, and X Y A B on their diamond
in the pad's own colours. No logos. The accent rule stays the salmon in
config/systems.cfg. The label is drawn by tools/relabel-cards.py, run after this.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(L.ROOT, "res", "cards", "classic", "DC.png")

BODY = L.hexc("D9DCDB")
PANEL = L.hexc("C3C6C6")     # VMU bay, the stick's collar, Start
WELL = L.hexc("9EA2A6")      # VMU window
CAP = L.hexc("B3B6B3")
EDGE = L.hexc("8E9298")      # d-pad outline
Y, X, B, A = L.hexc("7FD18C"), L.hexc("EBD320"), L.hexc("5B87E4"), L.hexc("FF7F78")

# Reference space: the photo's 964x1000, symmetric-ish about x=482. Scale 0.50.
K = 0.50
OX, OY = 320, 300
CX0, CY0 = 480, 508


def T(pts):
    return L.xform(pts, K, OX, OY, CX0, CY0)


def P(x, y):
    return T([(x, y)])[0]


def main():
    acc = L.accent("systems.cfg", "DC")
    c = L.Card(acc)

    # Outline, clockwise from the top centre: the round shoulders, the wings,
    # the prongs and the arched notch between them.
    out = [(482, 40), (640, 62), (760, 140), (800, 175), (890, 205), (932, 290),
           (936, 520), (925, 760), (925, 900), (905, 972), (870, 976),
           (800, 910), (748, 840), (700, 815), (590, 800), (482, 795),
           (372, 800), (262, 815), (225, 840), (170, 910), (110, 976), (70, 972),
           (40, 900), (35, 760), (24, 520), (28, 290), (70, 205), (165, 175),
           (205, 140), (324, 62)]
    c.poly(L.smooth(T(out), 12), BODY)

    def dot(x, y, r, fill):
        px, py = P(x, y)
        c.circle(px, py, r * K, fill)

    # VMU bay: an arched panel with its window.
    (ax, ay), (bx, by) = T([(322, 70), (640, 515)])
    c.rrect(ax, ay, bx, by, 150 * K, PANEL)
    (ax, ay), (bx, by) = T([(368, 205), (585, 445)])
    c.rrect(ax, ay, bx, by, 26 * K, WELL)
    # Stick: collar and cap.
    dot(130, 330, 105, L.mix(BODY, PANEL, 0.6))
    dot(130, 330, 66, CAP)
    # D-pad: outlined cross.
    for (x0, y0, x1, y1) in ((158, 455, 235, 612), (118, 497, 277, 572)):
        (ax, ay), (bx, by) = T([(x0, y0), (x1, y1)])
        c.rrect(ax - 4, ay - 4, bx + 4, by + 4, 8 * K, EDGE)
    for (x0, y0, x1, y1) in ((158, 455, 235, 612), (118, 497, 277, 572)):
        (ax, ay), (bx, by) = T([(x0, y0), (x1, y1)])
        c.rrect(ax, ay, bx, by, 8 * K, BODY)
    # Start: a triangle above the notch.
    c.poly(T([(468, 668), (522, 745), (414, 745)]), PANEL)
    # Face buttons: Y top, X left, B right, A bottom.
    dot(782, 332, 36, Y)
    dot(698, 408, 36, X)
    dot(864, 410, 36, B)
    dot(782, 486, 36, A)

    c.save(OUT)


if __name__ == "__main__":
    main()
