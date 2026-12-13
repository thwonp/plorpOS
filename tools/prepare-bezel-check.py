#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
from PIL import Image

spec = importlib.util.spec_from_file_location("prepare_bezel", Path(__file__).with_name("prepare-bezel.py"))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    png, info, out = (root / name for name in ("source.png", "source.info", "output.dtbz"))
    image = Image.new("RGBA", (720, 720), (220, 40, 10, 255))
    image.paste((0, 0, 0, 0), (0, 120, 720, 600))
    image.putpixel((0, 120), (20, 30, 40, 127))
    image.save(png)
    data = dict(width=720, height=720, left=0, top=120, right=0, bottom=120, opacity=1)
    info.write_text(json.dumps(data))
    module.prepare(png, info, out)
    original = out.read_bytes()
    assert struct.unpack("<4s6I", original[:28]) == (b"DTBZ", 720, 720, 0, 120, 720, 480)
    pos = 28 + 120 * 720 * 4
    assert original[pos:pos+4] == bytes(4), "opening must not retain inner shadows"
    assert original[28:32] == bytes((10, 40, 220, 255)), "border color must be retained"
    def rejected(text):
        info.write_text(text)
        try: module.prepare(png, info, out)
        except (ValueError, TypeError): pass
        else: raise AssertionError("invalid metadata accepted")
        assert out.read_bytes() == original, "failed conversion replaced the good output"
    for patch in (dict(width=721), dict(left=-1), dict(top=720), dict(opacity=float("nan")),
                  dict(opacity=2), dict(bottom=True), dict(width=100000), dict(height=0)):
        rejected(json.dumps(data | patch))
    rejected('{"width":720,"width":720}')
    rejected('not json')
    rejected('[]')
    info.write_text(json.dumps(data))
    image.putpixel((360, 360), (0, 0, 0, 255)); image.save(png)
    module.prepare(png, info, out)
    assert out.read_bytes()[28+(360*720+360)*4+3] == 0, "grid pixels must be stripped"
    assert out.read_bytes() == original, "screen content must not affect prepared borders"
    image.paste((0, 0, 0, 255), (0, 120, 720, 600)); image.save(png)
    try: module.prepare(png, info, out)
    except ValueError: pass
    else: raise AssertionError("fully opaque opening accepted as grid")
print("prepare-bezel: aperture, alpha, BGRA, malformed metadata and atomic replacement passed")
