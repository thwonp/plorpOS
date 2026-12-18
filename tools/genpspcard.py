#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/PSP.png, the classic card for the PSP shelf
(plorpos-0spp.20).

The set's measurements (640x820, card stock (28,31,42), a 12px accent rule at
y=587) and one flat mark, no strokes: a PSP-3000 seen from the front in the
accent, with the screen, four rounded d-pad keys, the nub and the
four face buttons cut out back to the card stock. The label is drawn by
tools/relabel-cards.py, run after this.

Shape. OUTLINE is the silhouette of a product photo (576x282, black PSP-3000),
taken as a mask only: the body's non-background pixels, symmetrised about the
vertical axis, smoothed, Douglas-Peucker simplified (0.4 px of 470) and
normalised to the body's bounding box (u across, v down, 0..1; right half, from
the top centre clockwise to the bottom centre). Body 470x195 px = aspect 2.41.
Everything else is in the same units, measured on the same photo: screen
u .213-.787, v .067-.851 (57 % x 78 % of the body, thin bezel above, thick
below); d-pad keys (no disc) around (.115,.431), .048 of the
width from it; nub (.115,.752) r .034; face buttons on a diamond
centred (.896,.431), spacing .0574, r .031. The bottom strip's buttons are left
out. The accent comes from config/systems-rotate.cfg, the PSP row's home
(tools/recolor-cards.py keeps the rule in step with it after a change).
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

TILT = 0.0
for _a in sys.argv[1:]:
    if _a.startswith("--tilt="):
        TILT = float(_a[7:])
_args = [a for a in sys.argv[1:] if not a.startswith("--")]
OUT = _args[0] if _args else os.path.join(L.ROOT, "res", "cards", "classic", "PSP.png")

OUTLINE = [(0.5, -0.0023), (0.8207, -0.0017), (0.8336, 0.0073), (0.8538, 0.0561),
           (0.8654, 0.0706), (0.8779, 0.0756), (0.9286, 0.0829), (0.9424, 0.0908),
           (0.9503, 0.105), (0.9572, 0.1313), (0.9719, 0.1952), (0.9815, 0.2534),
           (0.9896, 0.3131), (0.9966, 0.3953), (0.9999, 0.4895), (0.9959, 0.6046),
           (0.9886, 0.6865), (0.9833, 0.7264), (0.9738, 0.7847), (0.9599, 0.8494),
           (0.9505, 0.8845), (0.9426, 0.8986), (0.928, 0.9059), (0.8765, 0.9133),
           (0.8643, 0.9186), (0.8561, 0.9279), (0.8342, 0.9839), (0.8272, 0.9927),
           (0.8174, 0.9965), (0.5, 0.9971)]

# D-pad keys, in units of the whole group's width (centre 0,0, up key at the top).
# Measured on two photos of a real PSP-3000 d-pad (7.png 232 px group, the pink
# photo 1008 px group): key width .345/.355 (used .35), depth .40/.385 (used .395),
# vertical sides for 56 % of the depth, then a chamfer at exactly 45 degrees to
# the key axis (tip angle 90, measured 41-45), the tip .093/.124 of the group
# from the centre (used .092 for the unrounded corner; the .05 tip radius pulls
# the visible tip back to ~.11). Facing chamfers of neighbouring keys are then
# parallel lines x+y = -+KTIP, a channel of constant width sqrt(2)*KTIP = .130
# (measured .13/.175). Outer corners rounded to ~9 % of the key width, the tip
# to a blunt .05 radius (the photos' tips are clearly rounded).
KW, KTIP = .175, .092
KR_CORNER, KR_SHOULDER, KR_TIP = .031, .03, .05


def rounded(poly, radii, n=8):
    """The polygon with corner i replaced by a quadratic arc of radius ~radii[i]."""
    out = []
    m = len(poly)
    for i in range(m):
        r = radii[i]
        p0, v, p1 = poly[i - 1], poly[i], poly[(i + 1) % m]
        a = (p0[0] - v[0], p0[1] - v[1])
        b = (p1[0] - v[0], p1[1] - v[1])
        la, lb = math.hypot(*a), math.hypot(*b)
        ua, ub = (a[0] / la, a[1] / la), (b[0] / lb, b[1] / lb)
        phi = math.acos(max(-1, min(1, ua[0] * ub[0] + ua[1] * ub[1])))
        t = min(r / math.tan(phi / 2), la / 2, lb / 2)
        st = (v[0] + ua[0] * t, v[1] + ua[1] * t)
        en = (v[0] + ub[0] * t, v[1] + ub[1] * t)
        for k in range(n + 1):
            u = k / n
            out.append(((1 - u) ** 2 * st[0] + 2 * u * (1 - u) * v[0] + u * u * en[0],
                        (1 - u) ** 2 * st[1] + 2 * u * (1 - u) * v[1] + u * u * en[1]))
    return out


def dpad_keys():
    sy = -KTIP - KW          # where the sides end and the 45-degree chamfer starts
    up = rounded([(-KW, -.5), (KW, -.5), (KW, sy), (0, -KTIP), (-KW, sy)],
                 [KR_CORNER, KR_CORNER, KR_SHOULDER, KR_TIP, KR_SHOULDER])
    return [up, [(y, x) for x, y in up], [(-y, x) for x, y in up], [(x, -y) for x, y in up]]


# Photo d-pad: the four keys' overall extent is a square .149 of the body width
# on all three photos, centre (.112,.427); the card keeps .15 at (.115,.431).
# --tilt=DEG (test only) turns the group from the axis-aligned default.
DPAD_W, DPAD_U, DPAD_V = .15, .115, .431   # group width / body width, centre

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

    # D-pad: four separate rounded pentagon keys, flat in the cut-out colour.
    dx0, dy0 = P(DPAD_U, DPAD_V)
    t = math.radians(TILT)
    ct, st = math.cos(t), math.sin(t)
    for key in dpad_keys():
        pts = [(x * DPAD_W * BW, y * DPAD_W * BW) for x, y in key]
        c.poly([(dx0 + x * ct - y * st, dy0 + x * st + y * ct) for x, y in pts], stock)
    # The nub.
    disc(.115, .752, .034, stock)

    # Face buttons: dark discs with plain blue glyphs: triangle top, circle
    # right, cross bottom, square left.
    fu, fv, g, r = .896, .431, .0574, .031
    for dx, dy in ((0, -1), (1, 0), (0, 1), (-1, 0)):
        x, y = P(fu + dx * g, fv + dy * g * BW / BH)
        c.circle(x, y, r * BW, stock)
        gl = r * BW * .5
        if dy == -1:
            c.poly([(x, y - gl * 1.1), (x + gl, y + gl * .8), (x - gl, y + gl * .8)], acc)
            c.poly([(x, y - gl * .45), (x + gl * .45, y + gl * .5), (x - gl * .45, y + gl * .5)], stock)
        elif dx == 1:
            c.circle(x, y, gl, acc)
            c.circle(x, y, gl * .62, stock)
        elif dy == 1:
            q, w = gl * .9, gl * .32
            c.poly([(x - q, y - q + w), (x - q + w, y - q), (x + q, y + q - w), (x + q - w, y + q)], acc)
            c.poly([(x + q, y - q + w), (x + q - w, y - q), (x - q, y + q - w), (x - q + w, y + q)], acc)
        else:
            q, w = gl * .82, gl * .3
            c.rrect(x - q, y - q, x + q, y + q, 1, acc)
            c.rrect(x - q + w, y - q + w, x + q - w, y + q - w, 0, stock)

    c.save(OUT)


if __name__ == "__main__":
    main()
