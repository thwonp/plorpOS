#!/usr/bin/env python3
"""Make the built-in bezels, res/bezels/<tag>/*.bez, from the artists' PNGs in res/bezels/src.

Nothing is drawn here: art is cropped, scaled, turned and placed on black. Run it
after changing the art; the output is committed. --preview DIR also shows each one
on every screen, with a green picture in it.

  side.bez   the left bar's art and the right's    under.bez  above and below

Each is two strips with the picture's window between them. Diatom scales a strip to
its bar and puts it in the middle, so what is centred here is centred there.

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
            "n64": (0,), "dc": (0,)}
# Where letters stand further apart than the default that tells pieces apart.
GAPS = {"n64": 24, "a7800": 30}
VW, VH = 960, 720       # the window in the art made here
BAR = 120               # and the most a strip is thick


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


def pieces(im, gap, floor):
    """Split lettering that runs down a bar into its parts."""
    ink = (np.array(im).max(axis=(1, 2)) > floor)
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
    floor = 70 if tag == "md" else 24
    return trim(im.crop((8, 8, 236, 1072)), floor), trim(im.crop((1684, 8, 1912, 1072)), floor)


def centred(im, w, h):
    out = Image.new("RGB", (w, h))
    if im is not None:
        out.paste(im, ((w - im.width) // 2, (h - im.height) // 2))
    return out


def fit(im, fill, along, turned):
    """The art in a strip as thin as `fill` allows, so a thin bar shows it as large as it can."""
    if im is None:
        return None
    thick, length = (im.width, im.height) if turned else (im.height, im.width)
    k = min(BAR * fill / thick, along / length)
    im, n = scaled(im, k), round(thick * k / fill)
    return centred(im, n, VH) if turned else centred(im, VW, n)


def side(left, right, fill=0.72, height=0.86):
    a, b = (fit(im, fill, VH * height, True) for im in (left, right))
    x, w = a.width if a else 0, b.width if b else 0
    out = Image.new("RGB", (x + VW + w, VH))
    if a:
        out.paste(a, (0, 0))
    if b:
        out.paste(b, (x + VW, 0))
    return out, (x, 0, VW, VH)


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


def under(below, above=None, fill=0.58, width=0.5):
    a, b = (fit(im, fill, VW * width, False) for im in (above, below))
    y = a.height if a else 0
    out = Image.new("RGB", (VW, y + VH + b.height))
    if a:
        out.paste(a, (0, 0))
    out.paste(b, (0, y + VH))
    return out, (0, y, VW, VH)


def strips(name):
    """The four sides of art around its window, each trimmed to what is in it."""
    art = load(name)
    l, t, r, b = opening(art)
    im = flat(art)
    boxes = {"left": (0, t, l - 4, b), "right": (r + 4, t, art.width, b),
             "top": (0, 0, art.width, t - 4), "bottom": (0, b + 4, art.width, art.height)}
    return {k: im.crop(v) for k, v in boxes.items() if v[2] > v[0] and v[3] > v[1]}


def lamp(im):
    """The power light with its glow, which fades out before the edges."""
    px = np.array(im).astype(float)
    y = int(px.sum(axis=(1, 2)).argmax())
    px = px[max(0, y - 90):y + 90]
    h, w, _ = px.shape
    edge = np.minimum(np.linspace(0, 1, h), np.linspace(1, 0, h))[:, None] * 2
    edge = np.minimum(1, edge * 2) * np.minimum(1, np.minimum(np.arange(w), np.arange(w)[::-1]) / 8)[None, :]
    return trim(Image.fromarray((px * edge[..., None]).astype(np.uint8)), 8)


def fbneo():
    px = np.array(load("fbneo").convert("RGB")).astype(int)[:199]
    keep = np.clip((px.max(axis=2) - px.min(axis=2) - 60) * 4, 0, 255)
    return trim(Image.fromarray((px * keep[..., None] / 255).astype(np.uint8)))


def build():
    out = {}
    for tag, upright in CONSOLES.items():
        left, right = lettering(tag)
        out[tag] = {"side": side(left, right), "under": under(line(pieces(right, GAPS.get(tag, 14), 30 if tag == "a7800" else 40), upright))}
    for tag in ("gb", "gbc"):
        a, b = strips(tag + "-4_3"), strips(tag + "-1_1")
        out[tag] = {"side": side(lamp(a["left"]), trim(a["right"], 40), 0.62, 0.66),
                    "under": under(trim(b["bottom"], 40), trim(b["top"], 40) if tag == "gb" else None, 0.5, 0.8)}
    down = lambda im: im.rotate(-90, expand=True)
    word = trim(strips("gba-4_3")["bottom"])
    out["gba"] = {"side": side(None, down(word), 0.5, 0.6), "under": under(word)}
    for tag in ("ngp", "ngpc"):
        word = trim(strips(tag + "-1_1")["bottom"], 40)
        out[tag] = {"side": side(None, down(word), 0.5, 0.7), "under": under(word, None, 0.5, 0.7)}
    psp = strips("psp-4_3")
    sony, word = trim(psp["top"]), trim(psp["bottom"])
    out["psp"] = {"side": side(down(sony), down(word), 0.4, 0.5), "under": under(word, sony, 0.45)}
    gg = flat(load("tv-gg"))
    game, sega = trim(gg.crop((8, 90, 282, 372))), trim(gg.crop((1680, 20, 1900, 100)), 90)
    out["gg"] = {"side": side(game, sega), "under": under(game, None, 0.8)}
    p8 = flat(load("pico8"))
    p8 = Image.fromarray(np.where(np.array(p8).max(axis=2, keepdims=True) > 60, np.array(p8), 0).astype(np.uint8))
    star, name = trim(p8.crop((6, 330, 100, 480)), 60), trim(p8.crop((1150, 250, 1234, 530)), 60)
    out["pico8"] = {"side": side(star, name), "under": under(line([star, name], (0,)))}
    word = trim(flat(load("nds")).crop((400, 1005, 840, 1080)), 40)
    out["nds"] = {"side": side(None, down(word), 0.5, 0.6), "under": under(word, None, 0.5, 0.5)}
    out["arcade"] = {"side": side(fbneo(), fbneo(), 0.8), "under": under(fbneo(), None, 0.84)}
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
          "nds": (256, 384, 2 / 3),
          "gg": (160, 144, 4 / 3), "psp": (480, 272, 30 / 17), "sfc": (256, 224, 4 / 3)}


def strip(out, im, src, bar, win, pic):
    """One strip in the middle of its bar, as Diatom places it."""
    im = im.crop(src)
    if not im.width or not im.height:
        return
    bw, bh = bar[2] - bar[0], bar[3] - bar[1]
    along = pic[1] / win[1] if bh == pic[1] else pic[0] / win[0]
    k = min(along, bw / im.width if bh == pic[1] else bh / im.height)
    im = scaled(im, k)
    out.paste(im, (bar[0] + (bw - im.width) // 2, bar[1] + (bh - im.height) // 2))


def preview(made, tag, folder):
    w, h, a = SHAPES.get(tag, (320, 240, 4 / 3))
    for sw, sh in SCREENS:
        f = max(1, min(sw // w, sh // h))
        fits = (sw, round(sw / a)) if sw / a <= sh else (round(sh * a), sh)
        for pw, ph in sorted({(w * f, h * f), fits}):
            if sw - pw < 8 and sh - ph < 8:
                continue
            out = Image.new("RGB", (sw, sh))
            x0, y0 = (sw - pw) // 2, (sh - ph) // 2
            x1, y1 = x0 + pw, y0 + ph
            im, (x, y, ww, wh) = made["side" if x0 > y0 else "under"]
            if x0 > y0:
                strip(out, im, (0, 0, x, wh), (0, y0, x0, y1), (ww, wh), (pw, ph))
                strip(out, im, (x + ww, 0, im.width, wh), (x1, y0, sw, y1), (ww, wh), (pw, ph))
            else:
                strip(out, im, (0, 0, ww, y), (x0, 0, x1, y0), (ww, wh), (pw, ph))
                strip(out, im, (0, y + wh, ww, im.height), (x0, y1, x1, sh), (ww, wh), (pw, ph))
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
