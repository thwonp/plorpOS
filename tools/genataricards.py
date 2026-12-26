#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/A2600.png and A7800.png, the classic cards for the two
Atari shelves (plorpos-lxzb.3.2), on the set's card (tools/cardlib.py), flat and
without strokes. The 2600's mark is its joystick from above: the square base,
the boot and stick, the red button in its corner. The 7800's is its silver band
with the rainbow line and the cartridge slot over it. The labels are drawn by
tools/relabel-cards.py, run after this.
"""
import os

from cardlib import Card, ROOT, accent, hexc

DIR = os.path.join(ROOT, "res", "cards", "classic")


def a2600():
    c = Card(accent("systems.cfg", "A2600"))
    c.rrect(190, 170, 450, 430, 34, hexc("5C606B"))
    c.circle(320, 300, 84, hexc("3A3E4A"))
    c.circle(320, 300, 40, hexc("9CA0AA"))
    c.circle(232, 212, 24, hexc("E0452C"))
    c.save(os.path.join(DIR, "A2600.png"))


def a7800():
    c = Card(accent("systems.cfg", "A7800"))
    c.rrect(230, 176, 410, 216, 10, hexc("5C606B"))
    c.rrect(130, 240, 510, 396, 14, hexc("C9CDD3"))
    line = ("E0452C", "F08A24", "F2C62F", "3FA45B", "3E82D6", "7A55B8")
    w = 380 / len(line)
    for i, h in enumerate(line):
        c.rrect(130 + i * w, 338, 130 + (i + 1) * w, 354, 0, hexc(h))
    c.save(os.path.join(DIR, "A7800.png"))


if __name__ == "__main__":
    a2600()
    a7800()
