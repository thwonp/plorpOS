#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw Video's classic card, res/cards/classic/VIDEO.png: a television.

As tools/genmusecard.py draws Muse's: Video is no console, so there is no card
to copy. The fancy card is a photograph, see res/cards/fancy/SOURCE.md.

THE ACCENT, #E85D75, is clear of the reds already on the shelf (NES C4443A,
Master System C12216) and of PICO-8's pink FF77A8. The same value is
VIDEO_ACCENT in src/main.c; change one, change the other.

The card is the set's own (genmusecard.py has the measurements), with flat
shapes knocked out to the card stock and no strokes.

    tools/genvideocard.py
"""
import os

from PIL import Image, ImageDraw, ImageFont

import genmusecard as muse

ROSE = (0xE8, 0x5D, 0x75)
CLASSIC = os.path.join(muse.ROOT, "res", "cards", "classic", "VIDEO.png")


def classic():
    s, w, h = muse.SS, muse.W, muse.H
    im = Image.new("RGBA", (w * s, h * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=muse.RADIUS * s, fill=muse.STOCK + (255,))
    d.rectangle([0, muse.RULE_Y * s, w * s - 1, (muse.RULE_Y + muse.RULE_H) * s - 1], fill=ROSE + (255,))
    fg, bg = ROSE + (255,), muse.STOCK + (255,)

    def box(x, y, bw, bh, r, fill):
        d.rounded_rectangle([x * s, y * s, (x + bw) * s, (y + bh) * s], radius=r * s, fill=fill)

    def dot(cx, cy, r, fill):
        d.ellipse([(cx - r) * s, (cy - r) * s, (cx + r) * s, (cy + r) * s], fill=fill)

    tw, th, x, y = 330, 236, (w - 330) // 2, 214
    for dx in (-74, 74):                             # the antennas
        d.line([(w // 2 * s, (y + 6) * s), ((w // 2 + dx) * s, 138 * s)], fill=fg, width=13 * s)
        dot(w // 2 + dx, 138, 13, fg)
    box(x + 44, y + th - 14, 30, 34, 8, fg)          # the feet
    box(x + tw - 74, y + th - 14, 30, 34, 8, fg)
    box(x, y, tw, th, 34, fg)
    sw = tw - 108                                    # the screen, and a play triangle on it
    box(x + 22, y + 22, sw, th - 44, 24, bg)
    cx, cy, r = x + 22 + sw // 2 + 7, y + th // 2, 46
    d.polygon([((cx - r * .8) * s, (cy - r) * s), ((cx - r * .8) * s, (cy + r) * s), ((cx + r) * s, cy * s)], fill=fg)
    dot(x + tw - 44, y + 56, 16, bg)                 # two dials and the speaker
    dot(x + tw - 44, y + 108, 16, bg)
    for i in range(3):
        box(x + tw - 62, y + 150 + i * 18, 36, 8, 4, bg)
    im = im.resize((w, h), Image.LANCZOS)
    ImageDraw.Draw(im).text((w // 2, 727), "VIDEO", font=ImageFont.truetype(muse.FONT, 54),
                            fill=muse.LABEL + (255,), anchor="ms")
    im.save(CLASSIC)
    print(CLASSIC, os.path.getsize(CLASSIC), "bytes")


if __name__ == "__main__":
    classic()
