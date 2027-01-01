#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Make the built-in head of the headphones (HadesHrir.h) from MIT's original diffuse.zip.

Source: https://sound.media.mit.edu/resources/KEMAR/diffuse.zip
kemar_bank.py <diffuse.zip>           writes the header to stdout
kemar_bank.py --again <HadesHrir.h>   the header from the samples it has: whether it is as this program writes it
"""

import hashlib
import io
from pathlib import Path
import re
import struct
import sys
import zipfile

ARCHIVE = "a48e73137390626ef1e45d1de6a4d98530c6aa570e71b40f7c4442241ed5fa22"
# (degrees to the right, degrees up), in the order of the header: AEHead.cpp takes them by their place
DIRECTIONS = ((0, 0), (30, 0), (90, 0), (110, 0), (150, 0), (15, 0), (45, 0), (60, 0), (75, 0), (105, 0), (120, 0), (135, 0),
              (165, 0), (180, 0), (0, 20), (180, 20), (0, 40), (45, 40), (90, 40), (135, 40), (180, 40), (0, 60), (180, 60),
              (0, 90))
WAVE = struct.Struct("<4sI8sIHHIIHH4sI")
HEADER = """/*
 * KEMAR measurements by Bill Gardner and Keith Martin.
 * Copyright 1994 MIT Media Laboratory. Cite both authors when using the
 * data in research or commercial applications.
 * https://sound.media.mit.edu/resources/KEMAR.html
 *
 * Unmodified samples of 24 of its directions from diffuse.zip, SHA-256
 * a48e73137390626ef1e45d1de6a4d98530c6aa570e71b40f7c4442241ed5fa22
 * Stereo pairs (left, right) in time order at 44100 Hz. Positive angles
 * are to the listener's right. Swap ears for the reflected position.
 */
#pragma once

#include <array>
#include <cstdint>

namespace HADES::HRIR
{
// clang-format off
inline constexpr std::array<std::array<int16_t, 256>, 24> kRightSide{{
"""
FOOTER = """}};
// clang-format on

// What the measurements of a ring have less than the others before the sound, in samples:
// the highest ones start 0.2 ms earlier.
inline constexpr std::array<uint8_t, 24> kLate{0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,
                                               0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 11, 9};
} // namespace HADES::HRIR
"""


def bank(path):
    with path.open("rb") as stream:
        data = stream.read(226612)
    if len(data) != 226611 or hashlib.sha256(data).hexdigest() != ARCHIVE:
        raise ValueError("Unexpected MIT KEMAR data")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for angle, up in DIRECTIONS:
            entry = archive.getinfo(f"elev{up}/H{up}e{angle:03d}a.wav")
            if entry.file_size != WAVE.size + 512:
                raise ValueError(entry.filename)
            block = archive.read(entry)
            if WAVE.unpack_from(block) != (b"RIFF", 548, b"WAVEfmt ", 16, 1, 2,
                                          44100, 176400, 4, 16, b"data", 512):
                raise ValueError(entry.filename)
            samples = struct.unpack_from("<256h", block, WAVE.size)
            left, right = samples[::2], samples[1::2]
            if angle in (0, 180):
                if left != right:
                    raise ValueError("Asymmetric center")
            elif max(range(128), key=lambda i: abs(left[i])) <= max(
                    range(128), key=lambda i: abs(right[i])):
                raise ValueError("Unexpected ear order")
            yield samples


def written(header):
    """The samples of a header, as they are in it"""
    rows = [tuple(int(x) for x in re.findall(r"-?\d+", block))
            for block in re.findall(r"\{\{ //[^\n]*\n(.*?)\}\}", header, re.S)]
    if len(rows) != len(DIRECTIONS) or any(len(row) != 256 for row in rows):
        raise ValueError("Unexpected header")
    return rows


def render(heard):
    rows = [HEADER]
    for (angle, up), samples in zip(DIRECTIONS, heard, strict=True):
        rows.append(f"  {{{{ // {angle} degrees{f', {up} up' if up else ''}\n")
        for i in range(0, len(samples), 12):
            rows.append("    " + ", ".join(str(x) for x in samples[i:i + 12]) + ",\n")
        rows.append("  }},\n")
    rows.append(FOOTER)
    return "".join(rows).encode("ascii")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--again":
        text = Path(sys.argv[2]).read_bytes()
        same = render(written(text.decode("ascii"))) == text
        print("KEMAR-BANK", "PASSED: the header is as this program writes it" if same else "FAILED: the header has something else")
        sys.exit(not same)
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.stdout.buffer.write(render(bank(Path(sys.argv[1]))))
