#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""Dolby TrueHD tracks with objects for engine_objects.cpp, with the coder of ../../ffmpeg/tools/truehd_objects.py.

  object_scene.py <truehd_objects.py> <folder>

  places.thd  each speaker of a 7.1 in turn, and an object in the same place with the same sound: whoever plays the one or
              the other plays the same. Its LFE goes on all the time
  across.thd  the mix is a low tone in the center, and its only object that sounds, a high one that goes from the left of
              the listener to the right
  wrong.thd   the first one, and one of its checks is not the one of what was before it
  *.bed       the samples of the 7.1, 32 bits, in the order of FFmpeg"""
import array
import importlib.util
import math
import os
import random
import sys

RATE, UNIT = 48000, 40
# the corners and the walls of the room, as truehd_objects.oamd() takes them: FL FR FC SL SR BL BR
SPEAKERS = [(0, 0, 0), (62, 0, 0), (31, 0, 0), (0, 31, 0), (62, 31, 0), (0, 62, 0), (62, 62, 0)]
OVERHEAD = [(0, 0, 15), (62, 0, 15), (0, 62, 15), (62, 62, 15)]
# the channels of the coded 7.1 (L R C LFE Ls Rs Lb Rb), and where FFmpeg puts each one (FL FR FC LFE BL BR SL SR)
ORDER = [0, 1, 2, 3, 6, 7, 4, 5]


def write(tool, folder, name, seconds, mix, objects, places, wrong=None):
    """mix(n): the 8 samples of the 7.1 in its coded order; objects(n): the LFE and the 11 objects; places(n): of them."""
    stream = tool.Stream(12, 0, noise_table=[0] * 256, seed=1)
    data, bed = [], array.array("i")
    for unit in range(int(seconds * RATE / UNIT)):
        at = unit * UNIT
        rows = [mix(n) for n in range(at, at + UNIT)]
        own = [objects(n) for n in range(at, at + UNIT)]
        extra = b""
        # (the metadata of each 1536 samples, in the unit that has its first one)
        first = (at + 1535) // 1536 * 1536
        if first < at + UNIT:
            extra = tool.extra_data(tool.emdf(tool.oamd([places(first + 1536)], offset=first - at, updates=((0, 1536),))))
        stream.check_off = 1 if wrong == unit else 0
        data.append(stream.unit(rows, own, extra=extra))
        for row in rows:
            out = [0] * 8
            for channel, value in enumerate(row):
                out[ORDER[channel]] = value * 256
            bed.extend(out)
    with open(os.path.join(folder, name + ".thd"), "wb") as f:
        f.write(b"".join(data))
    with open(os.path.join(folder, name + ".bed"), "wb") as f:
        f.write(bed.tobytes())


def main():
    spec = importlib.util.spec_from_file_location("truehd_objects", sys.argv[1])
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    folder = sys.argv[2]
    full = 1 << 23

    each = 9600  # each speaker in turn, 0.2 s
    rng = random.Random(5)
    noise = [int(rng.gauss(0, 0.05) * full) for _ in range(each * 7)]

    def turn(n):
        speaker, part = n // each, n % each
        if speaker >= 7:
            return 7, 0
        fade = min(1.0, part / 480, (each - part) / 480)
        return speaker, int(noise[n] * fade)

    def lfe(n):
        return int(0.02 * full * math.sin(2 * math.pi * 50 * n / RATE))

    def mix(n):
        speaker, value = turn(n)
        row = [0] * 8
        row[3] = lfe(n)
        if speaker < 7:
            row[[0, 1, 2, 4, 5, 6, 7][speaker]] = value
        return row

    # (the objects are not in the order of the speakers)
    order = [4, 0, 9, 6, 2, 10, 1, 3, 7, 5, 8]

    def objects(n):
        speaker, value = turn(n)
        return [lfe(n)] + [value if which == speaker else 0 for which in order]

    def still(_):
        return [(SPEAKERS + OVERHEAD)[which] + (0, 0) for which in order]

    write(tool, folder, "places", 1.6, mix, objects, still)
    write(tool, folder, "wrong", 1.0, mix, objects, still, wrong=400)

    def low(n):
        return [0, 0, int(0.05 * full * math.sin(2 * math.pi * 400 * n / RATE)), 0, 0, 0, 0, 0]

    def high(n):
        return [0] * 6 + [int(0.1 * full * math.sin(2 * math.pi * 3000 * n / RATE))] + [0] * 5

    def across(n):
        return [(0, 0, 0, None, 0)] * 5 + [(min(62, n * 62 // RATE), 31, 0, 0, 0)] + [(0, 0, 0, None, 0)] * 5

    write(tool, folder, "across", 1.0, low, high, across)


if __name__ == "__main__":
    main()
