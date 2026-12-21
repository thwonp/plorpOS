#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw Video's two cards: res/cards/classic/VIDEO.png and res/cards/fancy/VIDEO.png.

As tools/genmusecard.py draws Muse's: Video is no console, so there is no
photograph and no card to copy. The mark on both is a clapperboard.

THE ACCENT, #E85D75, is clear of the reds already on the shelf (NES C4443A,
Master System C12216) and of PICO-8's pink FF77A8. The same value is
VIDEO_ACCENT in src/main.c; change one, change the other.

CLASSIC is the set's own card (genmusecard.py has the measurements), with flat
shapes knocked out to the card stock and no strokes. FANCY stands in the 384
canvas, its ink 369 px on the longer side, as res/cards/fancy/SOURCE.md asks.

    tools/genvideocard.py
"""
import os

from PIL import Image, ImageDraw, ImageFont

import genmusecard as muse

ROSE = (0xE8, 0x5D, 0x75)
CLASSIC = os.path.join(muse.ROOT, "res", "cards", "classic", "VIDEO.png")
FANCY = os.path.join(muse.ROOT, "res", "cards", "fancy", "VIDEO.png")


def bar(d, x, y, w, h, stripes, fill, gap, skew):
    """A clapper's bar: `stripes` slanted blocks, the ends cut square."""
    step = w / stripes
    for i in range(stripes):
        a = x + i * step
        d.polygon([(a + skew, y), (a + step - gap + skew, y), (a + step - gap, y + h), (a, y + h)], fill=fill)


def classic():
    s, w, h = muse.SS, muse.W, muse.H
    im = Image.new("RGBA", (w * s, h * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=muse.RADIUS * s, fill=muse.STOCK + (255,))
    d.rectangle([0, muse.RULE_Y * s, w * s - 1, (muse.RULE_Y + muse.RULE_H) * s - 1], fill=ROSE + (255,))
    bw, x0 = 320, (w - 320) // 2
    # the slate, a play triangle knocked out of it
    d.rounded_rectangle([x0 * s, 262 * s, (x0 + bw) * s, 462 * s], radius=22 * s, fill=ROSE + (255,))
    cx, cy, r = w // 2 + 8, 362, 58
    d.polygon([((cx - r * .8) * s, (cy - r) * s), ((cx - r * .8) * s, (cy + r) * s), ((cx + r) * s, cy * s)],
              fill=muse.STOCK + (255,))
    # the bar on it, and the one lifted, turned about the hinge at the left
    bar(d, x0 * s, 214 * s, bw * s, 36 * s, 5, ROSE + (255,), 16 * s, 18 * s)
    top = Image.new("RGBA", im.size, (0, 0, 0, 0))
    bar(ImageDraw.Draw(top), x0 * s, 166 * s, bw * s, 36 * s, 5, ROSE + (255,), 16 * s, -18 * s)
    top = top.rotate(14, resample=Image.BICUBIC, center=(x0 * s, 202 * s))
    im.alpha_composite(top)
    im = im.resize((w, h), Image.LANCZOS)
    ImageDraw.Draw(im).text((w // 2, 727), "VIDEO", font=ImageFont.truetype(muse.FONT, 54),
                            fill=muse.LABEL + (255,), anchor="ms")
    im.save(CLASSIC)
    print(CLASSIC, os.path.getsize(CLASSIC), "bytes")


def shade(size, top, bottom):
    g = Image.new("RGBA", (1, size[1]))
    for y in range(size[1]):
        k = y / (size[1] - 1)
        g.putpixel((0, y), tuple(round(a + (b - a) * k) for a, b in zip(top, bottom)) + (255,))
    return g.resize(size)


def fancy():
    s = 4
    n = 480 * s
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    x0, x1, y0, y1 = 60 * s, 420 * s, 176 * s, 420 * s
    # the slate: rose lacquer, a lit upper edge, a darker panel with the triangle
    m = Image.new("L", (n, n), 0)
    ImageDraw.Draw(m).rounded_rectangle([x0, y0, x1, y1], radius=20 * s, fill=255)
    im.paste(shade((n, n), (255, 138, 156), (150, 40, 62)), (0, 0), m)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([x0 + 14 * s, y0 + 58 * s, x1 - 14 * s, y1 - 14 * s], radius=12 * s, fill=(38, 32, 40, 255))
    cx, cy, r = (x0 + x1) // 2 + 8 * s, y0 + 144 * s, 54 * s
    d.polygon([(cx - r * .8, cy - r), (cx - r * .8, cy + r), (cx + r, cy)], fill=(246, 240, 242, 255))

    def stick(y, flip):
        lay = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        mask = Image.new("L", (n, n), 0)
        ImageDraw.Draw(mask).rounded_rectangle([x0, y, x1, y + 44 * s], radius=8 * s, fill=255)
        body = shade((n, n), (0, 0, 0), (0, 0, 0))
        b = ImageDraw.Draw(body)
        b.rectangle([0, 0, n, n], fill=(40, 34, 42, 255))
        k = 22 * s * (-1 if flip else 1)
        for i in range(-1, 7):
            a = x0 + i * 72 * s
            b.polygon([(a + k, y), (a + 36 * s + k, y), (a + 36 * s, y + 44 * s), (a, y + 44 * s)], fill=(244, 238, 240, 255))
        lay.paste(body, (0, 0), mask)
        return lay

    im.alpha_composite(stick(y0, False))
    top = stick(y0 - 50 * s, True).rotate(15, resample=Image.BICUBIC, center=(x0 + 14 * s, y0 - 8 * s))
    im.alpha_composite(top)
    d = ImageDraw.Draw(im)
    d.ellipse([x0 + 8 * s, y0 - 18 * s, x0 + 32 * s, y0 + 6 * s], fill=(210, 205, 210, 255), outline=(90, 84, 92, 255), width=3 * s)
    im = im.crop(im.getchannel("A").getbbox())
    k = 369.0 / max(im.size)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (384, 384), (0, 0, 0, 0))
    out.paste(im, ((384 - im.width) // 2, (384 - im.height) // 2), im)
    out.save(FANCY)
    print(FANCY, "ink", out.getchannel("A").getbbox())


if __name__ == "__main__":
    classic()
    fancy()
