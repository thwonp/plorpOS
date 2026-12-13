#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare a KNULLI PNG + .info pair for the local DTBZ prototype.

No downloads, artwork or license grants are included. Keep source attribution
and license notices beside the output when installing or sharing a pack.
"""
import argparse
import json
import math
from pathlib import Path
import struct
from PIL import Image


def pairs(items):
    out = {}
    for key, value in items:
        if key in out:
            raise ValueError(f"duplicate metadata key: {key}")
        out[key] = value
    return out


def prepare(png, info, output):
    if info.stat().st_size > 16384:
        raise ValueError("metadata exceeds 16 KiB")
    data = json.loads(info.read_text(), object_pairs_hook=pairs)
    if not isinstance(data, dict):
        raise ValueError("metadata must be an object")
    keys = ("width", "height", "left", "top", "right", "bottom")
    if any(type(data.get(k)) is not int for k in keys):
        raise ValueError("dimensions and insets must be integers")
    w, h, left, top, right, bottom = (data[k] for k in keys)
    if not 1 <= w <= 1024 or not 1 <= h <= 1024:
        raise ValueError("canvas must be 1..1024 pixels per axis")
    if min(left, top, right, bottom) < 0 or left + right >= w or top + bottom >= h:
        raise ValueError("invalid aperture")
    opacity = data.get("opacity", 1.0)
    if type(opacity) not in (int, float) or not math.isfinite(opacity) or not 0 <= opacity <= 1:
        raise ValueError("opacity must be finite and between 0 and 1")
    with Image.open(png) as source:
        if source.format != "PNG" or source.size != (w, h):
            raise ValueError("PNG must match metadata canvas exactly")
        image = source.convert("RGBA")
    # Bezels decorate outside the game. Strip grids, glass and inner shadows
    # from the entire opening, leaving screen effects to the shader chain.
    hole = (left, top, w - right, h - bottom)
    alpha_min, _ = image.getchannel("A").crop(hole).getextrema()
    if alpha_min == 255:
        raise ValueError("aperture is entirely opaque")
    image.paste((0, 0, 0, 0), hole)
    if opacity != 1:
        image.putalpha(image.getchannel("A").point(lambda a: round(a * opacity)))
    payload = struct.pack("<4s6I", b"DTBZ", w, h, left, top, w-left-right, h-top-bottom)
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = output.with_suffix(output.suffix + ".tmp")
    temp.write_bytes(payload + image.tobytes("raw", "BGRA"))
    temp.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("png", type=Path)
    parser.add_argument("info", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.resolve() in (args.png.resolve(), args.info.resolve()):
        parser.error("output must not overwrite an input")
    try:
        prepare(args.png, args.info, args.output)
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.exit(1, f"bezel: {error}\n")
