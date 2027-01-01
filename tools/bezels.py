#!/usr/bin/env python3
"""Fit the bezel art in res/bezels/src to every screen: res/bezels/<tag>/<screen>-<picture>.bez

Run it after changing the art or adding a screen; the output is committed.
--preview DIR also writes each one as a PNG with a green picture in it.

A .bez file is "BEZ1", then width and height (u32, little-endian), then runs of
pixels, one u32 each: (length - 1) << 24 | 0xRRGGBB.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "res", "bezels")
SCREENS = [(1024, 768), (1280, 720), (720, 480), (640, 480), (752, 560),
           (480, 800), (720, 720), (1600, 1440)]
SYSTEMS = {"gb": (160, 144), "gbc": (160, 144), "gba": (240, 160)}


def pictures(w, h, sw, sh):
    """Where Diatom puts a w x h picture in Integer and in Aspect (diatom's src/scale.c)."""
    f = max(1, min(sw // w, sh // h))
    out = {(w * f, h * f)}
    if sw * h <= sh * w:
        out.add((sw, int(sw * h / w + 0.5)))
    else:
        out.add((int(sh * w / h + 0.5), sh))
    return sorted(p for p in out if p != (sw, sh))


def opening(a):
    """The see-through part of the art, found from its middle outwards."""
    h, w = a.shape
    row, col = a[h // 2] >= 250, a[:, w // 2] >= 250
    left = right = w // 2
    top = bottom = h // 2
    while left > 0 and not row[left - 1]:
        left -= 1
    while right < w and not row[right]:
        right += 1
    while top > 0 and not col[top - 1]:
        top -= 1
    while bottom < h and not col[bottom]:
        bottom += 1
    return left, top, right, bottom


def sideways(sw, sh, pw, ph):
    """Advance lettering with room only beside the picture: turned to read down the right bar."""
    art = Image.open(os.path.join(ROOT, "src", "gba-4_3.png")).convert("RGBA")
    flat = Image.new("RGBA", art.size, (0, 0, 0, 255))
    flat.alpha_composite(art)
    bottom = opening(np.array(art)[..., 3])[3] + 4
    under = flat.convert("RGB").crop((0, bottom, art.width, art.height))
    word = under.crop(under.convert("L").point(lambda v: 255 if v > 24 else 0).getbbox())
    k = ph / art.height * 1.3
    word = word.resize((round(word.width * k), round(word.height * k)), Image.LANCZOS).rotate(-90, expand=True)
    out = Image.new("RGB", (sw, sh))
    bar = (sw - pw) // 2
    out.paste(word, (sw - bar + (bar - word.width) // 2, (sh - word.height) // 2))
    return np.array(out)


def source(tag, sw, sh, pw, ph):
    if sw * 9 == sh * 16 and ph == sh:
        return "16_9"
    return "1_1" if sh >= sw and tag != "gba" else "4_3"


def fit(tag, sw, sh, pw, ph):
    if tag == "gba" and ph == sh:
        return sideways(sw, sh, pw, ph)
    kind = source(tag, sw, sh, pw, ph)
    art = Image.open(os.path.join(ROOT, "src", f"{tag}-{kind}.png")).convert("RGBA")
    l, t, r, b = opening(np.array(art)[..., 3])
    flat = Image.new("RGBA", art.size, (0, 0, 0, 255))
    flat.alpha_composite(art)
    flat = flat.convert("RGB")
    x0, y0 = (sw - pw) // 2, (sh - ph) // 2
    kx, ky = pw / (r - l), ph / (b - t)
    if x0 > l * kx + 1 and l > 8:       # a bar wider than the art: no hard edge where it stops
        px = np.array(flat).astype(float)
        n = l // 8
        px[:, :n] *= np.linspace(0, 1, n)[None, :, None]
        flat = Image.fromarray(px.astype(np.uint8))
    out = Image.new("RGB", (sw, sh))

    def part(box, x, y):
        box = tuple(box)
        if box[2] > box[0] and box[3] > box[1]:
            size = (max(1, round((box[2] - box[0]) * kx)), max(1, round((box[3] - box[1]) * ky)))
            out.paste(flat.crop(box).resize(size, Image.LANCZOS), (round(x), round(y)))

    W, H = art.size
    part((0, 0, W, t), x0 - l * kx, y0 - t * ky)
    # The lettering under the picture moves up when the bar is shorter than the art's.
    gap = next((i for i in range(4, H - b) if np.array(flat)[b + i].max() > 40), 0)
    room = sh - y0 - ph
    skip = min(gap, max(0, H - b - int(room / ky)))
    part((0, b + skip, W, H), x0 - l * kx, y0 + ph)
    part((0, t, l, b), x0 - l * kx, y0)
    part((r, t, W, b), x0 + pw, y0)
    px = np.array(out)
    px[y0:y0 + ph, x0:x0 + pw] = 0
    return px


def encode(px):
    h, w, _ = px.shape
    p = px.astype(np.uint32)
    v = (p[..., 0] << 16 | p[..., 1] << 8 | p[..., 2]).ravel()
    starts = np.flatnonzero(np.r_[True, v[1:] != v[:-1]])
    lens = np.diff(np.r_[starts, v.size])
    runs = []
    for s, n in zip(starts, lens):
        while n > 0:
            k = min(int(n), 256)
            runs.append((k - 1) << 24 | int(v[s]))
            n -= k
    return b"BEZ1" + struct.pack("<II", w, h) + np.array(runs, "<u4").tobytes()


def main():
    preview = sys.argv[2] if sys.argv[1:2] == ["--preview"] else None
    for tag, (w, h) in SYSTEMS.items():
        os.makedirs(os.path.join(ROOT, tag), exist_ok=True)
        for sw, sh in SCREENS:
            for pw, ph in pictures(w, h, sw, sh):
                px = fit(tag, sw, sh, pw, ph)
                name = f"{sw}x{sh}-{pw}x{ph}"
                with open(os.path.join(ROOT, tag, name + ".bez"), "wb") as f:
                    f.write(encode(px))
                if preview:
                    y, x = (sh - ph) // 2, (sw - pw) // 2
                    px[y:y + ph, x:x + pw] = (90, 140, 90)
                    Image.fromarray(px).save(os.path.join(preview, f"{tag}-{name}.png"))


if __name__ == "__main__":
    main()
