#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw the Apps shelf's cards (Android): res/cards/{classic,fancy}/APPS.png.
A phone's app drawer, nine tiles. Classic is one accent and its shades on the
set's card (cardlib.py); fancy is the tiles alone, 384x384 on transparent, the
grid 96% of the frame as SOURCE.md has the photographs.

  usage: genappscard.py [outdir]   (default: res/cards)
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

from cardlib import Card, H, ROOT, STOCK, W, hexc, mix

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "res", "cards")
FONT = os.path.join(ROOT, "res", "fonts", "head.ttf")
ACC = hexc("3DDC84")            # main.c's APPS_ACCENT
SHADE = [0, .35, .15, .5, 0, .35, .15, .5, .1]


def classic():
    c = Card(ACC)
    side, gap = 96, 30
    x0, y0 = (W - 3 * side - 2 * gap) / 2, 300 - (3 * side + 2 * gap) / 2
    for i in range(9):
        x, y = x0 + i % 3 * (side + gap), y0 + i // 3 * (side + gap)
        c.rrect(x, y, x + side, y + side, 22, mix(ACC, STOCK, SHADE[i]))
    im = c.im.resize((W, H), Image.LANCZOS)
    f = ImageFont.truetype(FONT, 54)
    text, track = "APPS", 6
    w = sum(f.getlength(t) + track for t in text) - track
    x, d = (W - w) / 2, ImageDraw.Draw(im)
    for t in text:
        d.text((x, 727), t, font=f, fill=(239, 239, 244, 255), anchor="ls")
        x += f.getlength(t) + track
    im.save(os.path.join(OUT, "classic", "APPS.png"))


def fancy():
    ss, n = 4, 384
    side, gap = 105, 27
    im = Image.new("RGBA", (n * ss, n * ss), (0, 0, 0, 0))
    o = (n - 3 * side - 2 * gap) / 2
    tint = ["3DDC84", "4C8DF6", "F5B83D", "F0605C", "8A5CD6", "2FC4C9", "F58A3D", "5BC24A", "E867A8"]
    for i, t in enumerate(tint):
        x, y = (o + i % 3 * (side + gap)) * ss, (o + i // 3 * (side + gap)) * ss
        s = side * ss
        face = Image.new("RGBA", (s, s))
        fd = ImageDraw.Draw(face)
        for k in range(s):         # lit from above, as the photographs are
            fd.line([0, k, s, k], fill=mix(mix(hexc(t), (255, 255, 255), .22), mix(hexc(t), (0, 0, 0), .22), k / s) + (255,))
        m = Image.new("L", (s, s), 0)
        ImageDraw.Draw(m).rounded_rectangle([0, 0, s - 1, s - 1], radius=26 * ss, fill=255)
        im.paste(face, (int(x), int(y)), m)
    im.resize((n, n), Image.LANCZOS).save(os.path.join(OUT, "fancy", "APPS.png"))


classic()
fancy()
