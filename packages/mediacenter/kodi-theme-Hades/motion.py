#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""How long things take to move in the skin: a few times with a name (xml/Constants_Hades.xml), and none of its own.

  motion.py <xml folder>         tells the times that are written by hand, and fails if there is one
  motion.py --fix <xml folder>   writes in their place the name of the nearest one

How much moves, or whether anything does, is of the user (guilib/HadesLook.h) and is seen to by Kodi in one place
(CAnimation, CScroller, CGUIImage): no condition is needed for it in the XML. 0 is not a movement: it places something.
"""
import re
import sys
from pathlib import Path

TIMES = {"HadesTimeQuick": 120, "HadesTimeShort": 200, "HadesTimeMedium": 300, "HadesTimeLong": 400, "HadesTimeScene": 600}
# what goes on while something is waited for
BEATS = {"HadesTimeBeat": 900, "HadesTimeTurn": 1500}
# what gives way by itself, slower than anything that is asked for
SLOW = {"HadesTimeGround": 1800}
MOVES = re.compile(r"<(?:animation|effect)\b[^>]*>")
TIME = re.compile(r'\btime="([^"]*)"')
FADES = re.compile(r"(<(?:fadetime|scrolltime)\b[^>]*>)([^<]*)(?=<)")


def named(text, again=False):
    """The name of the time of the list that is nearest to this one, or the text if it is right as it is."""
    if text in TIMES or text in BEATS or text in SLOW or text == "0" or not text.isdigit():
        return text
    times = BEATS if again else TIMES
    return min(times, key=lambda name: abs(times[name] - int(text)))


def pieces(text):
    """Text with every time by its name, and those that were not."""
    loose = []

    def one(value, again=False):
        name = named(value, again)
        if name != value:
            loose.append(value)
        return name

    again = False

    def moves(match):
        nonlocal again
        tag = match[0]
        if tag.startswith("<animation"):
            again = 'pulse="true"' in tag or 'loop="true"' in tag
        return TIME.sub(lambda time: f'time="{one(time[1], again)}"', tag)

    text = MOVES.sub(moves, text)
    text = FADES.sub(lambda match: match[1] + one(match[2].strip()), text)
    return text, loose


def main(argv):
    fix = argv[:1] == ["--fix"]
    failed = 0
    for file in sorted(Path(argv[-1]).glob("*.xml")):
        text = file.read_bytes().decode()
        right, loose = pieces(text)
        if fix and loose:
            file.write_bytes(right.encode())
            print(f"{file.name}: {len(loose)}")
        elif loose:
            failed += len(loose)
            print(f"{file.name}: times written by hand: {', '.join(loose)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
