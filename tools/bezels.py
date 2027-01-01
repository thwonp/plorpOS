#!/usr/bin/env python3
"""Make the built-in bezels, res/bezels/<tag>/*.bez, from the artists' PNGs in res/bezels/src.

Nothing is drawn here: art is cropped, scaled, turned and placed on black. Run it
after changing the art; the output is committed. --preview DIR also shows each one
on every screen, with a green picture in it.

  side.bez   bars left and right      under.bez  bars above and below
  *-narrow   the same for a bar too thin for the first, so lettering is never cut

A .bez file is "BEZ2", then width, height and the picture's window x, y, w, h
(u32, little-endian), then runs of pixels, one u32 each: (length - 1) << 24 | 0xRRGGBB.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "res", "bezels")

# TV consoles: which pieces of the right-hand lettering, from the top, stay upright
# when the rest is turned to read along the bottom bar.
CONSOLES = {"a2600": (0, 2), "a7800": (0, 2), "nes": (), "sfc": (0,), "sms": (), "md": (),
            "segacd": (), "32x": (0,), "pce": (), "neogeo": (0, 2), "ps": (0,), "saturn": (0,),
            "n64": (0,), "dc": (0,), "arcade": ()}
# Where letters stand further apart than the default that tells pieces apart.
GAPS = {"n64": 24, "a7800": 30}
VW, VH = 960, 720       # the window in the art made here
SIDE, SIDE_NARROW, UNDER, UNDER_NARROW = 120, 58, 120, 72


def load(name):
    return Image.open(os.path.join(ROOT, "src", name + ".png")).convert("RGBA")


def flat(im):
    out = Image.new("RGBA", im.size, (0, 0, 0, 255))
    out.alpha_composite(im)
    return out.convert("RGB")


def opening(im):
    """The see-through part of the art, found from its middle outwards."""
    a = np.array(im)[..., 3]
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


def trim(im, floor=24):
    box = im.convert("L").point(lambda v: 255 if v > floor else 0).getbbox()
    return im.crop(box)


def scaled(im, k):
    return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)


def pieces(im, gap):
    """Split lettering that runs down a bar into its parts."""
    ink = (np.array(im).max(axis=(1, 2)) > 30)
    out, start, last = [], None, None
    for y in np.flatnonzero(ink):
        if start is None:
            start = y
        elif y - last > gap:
            out.append((start, last + 1))
            start = y
        last = y
    out.append((start, last + 1))
    return [trim(im.crop((0, a, im.width, b))) for a, b in out if b - a > 8]


def lettering(tag):
    """The left and right bars' lettering on black, without the TV around it."""
    art = np.array(flat(load("tv-" + tag))).astype(int)
    if tag == "32x":                                    # its bars are yellow
        keep = np.clip((art[..., 2] - art[..., 0] * 0.55 - 10) * 6, 0, 255)
    else:
        blank = np.array(flat(load("tv-blank"))).astype(int)
        keep = np.clip((np.abs(art - blank).max(axis=2) - (16 if tag == "a7800" else 36)) * 6, 0, 255)
    if tag == "md":                                     # a line of its grid shows through
        keep[975:] = 0
    px = (art * keep[..., None] / 255).astype(np.uint8)
    im = Image.fromarray(px)
    return trim(im.crop((8, 8, 236, 1072))), trim(im.crop((1684, 8, 1912, 1072)))


def canvas(left, top):
    return Image.new("RGB", (VW + 2 * left, VH + 2 * top)), (left, top, VW, VH)


def side(left, right, bar, fill=0.72, height=0.86):
    out, win = canvas(bar, 0)
    for im, x in ((left, 0), (right, bar + VW)):
        if im is not None:
            im = scaled(im, min(bar * fill / im.width, VH * height / im.height))
            out.paste(im, (x + (bar - im.width) // 2, (VH - im.height) // 2))
    return out, win


def line(parts, upright):
    """Lettering that runs down a bar, set out along a line instead."""
    parts = [p if i in upright else p.rotate(90, expand=True) for i, p in enumerate(parts)]
    tall = max(p.height for p in parts)
    gap = tall // 3
    out = Image.new("RGB", (sum(p.width for p in parts) + gap * (len(parts) - 1), tall))
    x = 0
    for p in parts:
        out.paste(p, (x, (tall - p.height) // 2))
        x += p.width + gap
    return out


def under(word, bar, fill=0.58, width=0.5):
    out, win = canvas(0, bar)
    word = scaled(word, min(bar * fill / word.height, VW * width / word.width))
    out.paste(word, ((VW - word.width) // 2, bar + VH + (bar - word.height) // 2))
    return out, win


def whole(name, lift=False):
    """Art used as it is, around its own window; lift closes the gap above its lettering."""
    art = load(name)
    l, t, r, b = opening(art)
    im = flat(art)
    if lift:
        low = im.crop((0, b + 4, art.width, art.height))
        box = low.convert("L").point(lambda v: 255 if v > 40 else 0).getbbox()
        word = low.crop((0, box[1], art.width, box[3]))
        out = Image.new("RGB", (art.width, b + word.height + 6))
        out.paste(im.crop((0, 0, art.width, b)), (0, 0))
        out.paste(word, (0, b + 3))
        im = out
    return im, (l, t, r - l, b - t)


def faded(made, n):
    """A glow that reaches the art's edge ends softly when the bar is wider."""
    im, win = made
    px = np.array(im).astype(float)
    px[:, :n] *= np.linspace(0, 1, n)[None, :, None]
    return Image.fromarray(px.astype(np.uint8)), win


def below(name):
    """Just the lettering under the window."""
    art = load(name)
    return trim(flat(art).crop((0, opening(art)[3] + 4, art.width, art.height)))


def build():
    out = {}
    for tag, upright in CONSOLES.items():
        left, right = lettering(tag)
        word = line(pieces(right, GAPS.get(tag, 14)), upright)
        out[tag] = {"side": side(left, right, SIDE), "side-narrow": side(left, right, SIDE_NARROW),
                    "under": under(word, UNDER), "under-narrow": under(word, UNDER_NARROW)}
    for tag in ("gb", "gbc"):
        out[tag] = {"side": faded(whole(tag + "-4_3"), 10), "under": whole(tag + "-1_1", True)}
    word = below("gba-4_3")
    out["gba"] = {"side": side(None, word.rotate(-90, expand=True), 100, 0.6, 0.6), "under": whole("gba-4_3")}
    for tag in ("ngp", "ngpc"):
        out[tag] = {"side": whole(tag + "-4_3"), "under": whole(tag + "-1_1"),
                    "under-narrow": under(below(tag + "-1_1"), 24, 0.8)}
    out["psp"] = {"under": whole("psp-4_3"), "under-narrow": under(below("psp-4_3"), 48),
                  "side": side(None, below("psp-4_3").rotate(-90, expand=True), SIDE_NARROW)}
    gg = flat(load("tv-gg"))
    game, sega = trim(gg.crop((8, 90, 282, 372))), trim(gg.crop((1680, 20, 1900, 100)), 90)
    out["gg"] = {"side": side(game, sega, SIDE), "side-narrow": side(game, sega, SIDE_NARROW),
                 "under": under(game, UNDER, 0.8), "under-narrow": under(game, UNDER_NARROW, 0.84)}
    p8 = flat(load("pico8"))
    star, name = trim(p8.crop((6, 330, 100, 480)), 60), trim(p8.crop((1150, 250, 1234, 530)), 60)
    out["pico8"] = {"side": side(star, name, SIDE), "side-narrow": side(star, name, SIDE_NARROW),
                    "under": under(line([star, name], (0,)), UNDER),
                    "under-narrow": under(line([star, name], (0,)), 48)}
    return out


def encode(im, win):
    p = np.array(im).astype(np.uint32)
    x, y, w, h = win
    p[y:y + h, x:x + w] = 0
    v = (p[..., 0] << 16 | p[..., 1] << 8 | p[..., 2]).ravel()
    starts = np.flatnonzero(np.r_[True, v[1:] != v[:-1]])
    lens = np.diff(np.r_[starts, v.size])
    runs = []
    for s, n in zip(starts, lens):
        while n > 0:
            k = min(int(n), 256)
            runs.append((k - 1) << 24 | int(v[s]))
            n -= k
    return b"BEZ2" + struct.pack("<6I", im.width, im.height, *win) + np.array(runs, "<u4").tobytes()


SCREENS = [(1024, 768), (1280, 720), (720, 480), (640, 480), (752, 560),
           (480, 800), (720, 720), (1600, 1440)]
SHAPES = {"gb": (160, 144, 10 / 9), "gbc": (160, 144, 10 / 9), "gba": (240, 160, 1.5),
          "ngp": (160, 152, 20 / 19), "ngpc": (160, 152, 20 / 19), "pico8": (128, 128, 1),
          "gg": (160, 144, 4 / 3), "psp": (480, 272, 30 / 17), "sfc": (256, 224, 4 / 3)}


def pick(made, sw, sh, pw, ph):
    """Diatom's choice of file, for the previews."""
    bx, by = (sw - pw) // 2, (sh - ph) // 2
    kind = "side" if bx > by else "under"
    if kind not in made:
        return None
    im, (x, y, w, h) = made[kind]
    need, bar = ((im.width - x - w) * pw / w, bx) if kind == "side" else ((im.height - y - h) * ph / h, by)
    return kind + "-narrow" if need > bar * 1.1 and kind + "-narrow" in made else kind


def preview(made, tag, folder):
    w, h, a = SHAPES.get(tag, (320, 240, 4 / 3))
    for sw, sh in SCREENS:
        f = max(1, min(sw // w, sh // h))
        fits = (sw, round(sw / a)) if sw / a <= sh else (round(sh * a), sh)
        for pw, ph in sorted({(w * f, h * f), fits}):
            if sw - pw < 8 and sh - ph < 8:
                continue
            kind = pick(made, sw, sh, pw, ph)
            out = Image.new("RGB", (sw, sh))
            x0, y0 = (sw - pw) // 2, (sh - ph) // 2
            if kind:
                im, (x, y, ww, wh) = made[kind]
                im = im.resize((round(im.width * pw / ww), round(im.height * ph / wh)), Image.LANCZOS)
                out.paste(im, (round(x0 - x * pw / ww), round(y0 - y * ph / wh)))
            out.paste((90, 140, 90), (x0, y0, x0 + pw, y0 + ph))
            out.save(os.path.join(folder, f"{tag}-{sw}x{sh}-{pw}x{ph}.png"))


def main():
    folder = sys.argv[2] if sys.argv[1:2] == ["--preview"] else None
    for tag, made in build().items():
        os.makedirs(os.path.join(ROOT, tag), exist_ok=True)
        for kind, (im, win) in made.items():
            with open(os.path.join(ROOT, tag, kind + ".bez"), "wb") as f:
                f.write(encode(im, win))
        if folder:
            preview(made, tag, folder)


if __name__ == "__main__":
    main()
