# SPDX-License-Identifier: MIT
"""Shared drawing bits for the device-silhouette classic cards (PSP, N64, DC,
SATURN): the card's measurements, the accent lookup, a supersampled canvas and
a smooth closed outline. Flat shapes only, no strokes.
"""
import os

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 640, 820
STOCK = (28, 31, 42)
RULE_Y, RULE_H = 587, 12
RADIUS = 28
SS = 4


def accent(cfg, key):
    with open(os.path.join(ROOT, "config", cfg)) as f:
        for line in f:
            fld = line.split("|")
            if fld[0] == "sys" and fld[4].strip() == key:
                v = int(fld[6], 16)
                return (v >> 16 & 255, v >> 8 & 255, v & 255)
    raise SystemExit("no %s row in config/%s" % (key, cfg))


def hexc(h):
    v = int(h, 16)
    return (v >> 16 & 255, v >> 8 & 255, v & 255)


def mix(a, b, k):
    """a toward b: k=0 is a, k=1 is b."""
    return tuple(round(x + (y - x) * k) for x, y in zip(a, b))


class Card:
    """A 640x820 card canvas. Draw in card pixels; everything is scaled by SS."""

    def __init__(self, acc):
        self.im = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)
        self.d.rounded_rectangle([0, 0, W * SS - 1, H * SS - 1], radius=RADIUS * SS,
                                 fill=STOCK + (255,))
        self.d.rectangle([0, RULE_Y * SS, W * SS - 1, (RULE_Y + RULE_H) * SS - 1],
                         fill=acc + (255,))

    def poly(self, pts, fill):
        self.d.polygon([(x * SS, y * SS) for x, y in pts], fill=fill + (255,))

    def circle(self, x, y, r, fill):
        self.d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=fill + (255,))

    def rrect(self, x0, y0, x1, y1, r, fill):
        self.d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=r * SS,
                                 fill=fill + (255,))

    def save(self, path):
        self.im.resize((W, H), Image.LANCZOS).save(path)
        print(path, os.path.getsize(path), "bytes")


def smooth(pts, steps=14, closed=True):
    """Catmull-Rom spline through pts; the outline of a flat shape."""
    n = len(pts)
    out = []
    for i in range(n if closed else n - 1):
        p0, p1, p2, p3 = (pts[(i - 1) % n], pts[i], pts[(i + 1) % n], pts[(i + 2) % n])
        for s in range(steps):
            t = s / steps
            t2, t3 = t * t, t * t * t
            out.append(tuple(0.5 * ((2 * p1[k]) + (-p0[k] + p2[k]) * t
                                    + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2
                                    + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3)
                             for k in (0, 1)))
    return out


def xform(pts, k, ox, oy, cx, cy):
    """Scale pts by k about (cx, cy) in source space, then put that point at (ox, oy)."""
    return [((x - cx) * k + ox, (y - cy) * k + oy) for x, y in pts]


def mirror(half, cx):
    """The right half (top to bottom) plus its reflection about x=cx, as one closed outline."""
    return list(half) + [(2 * cx - x, y) for x, y in reversed(half)]
