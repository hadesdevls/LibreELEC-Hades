#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Make HadesHeads.h, the heads of people that the headphones have, from the measurements of the HUTUBS database.

    heads_bank.py --kodi TREE HRIRs.zip > HadesHeads.h
    heads_bank.py --kodi TREE --study FOLDER HRIRs.zip

Source: https://doi.org/10.14279/depositonce-8487 (HRIRs.zip), CC BY 4.0.
Instead of the archive, a folder with the files that were chosen will do: they are checked too, and nothing of them runs.
The code of Kodi that reads the file of a user makes them, so TREE is a tree of Kodi with the patches of Hades. The compiler
is that of $CXX, or g++. Where the zlib of the system has no headers, $ZLIB is a folder with include/ and lib/libz.a,
and $FFMPEG one with those of libavutil and lib/libavutil.a.

With --study, FOLDER gets the heads of everybody, and heads_choose.py says which ones to choose and what to ask: HEADS and
QUESTIONS are what it said.
"""
import argparse
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import zipfile

ARCHIVE = "fe7b03dad4b6aa0f2a57a47e8ee3c7040314fb17e37eb8c7a32e87eee8619757"
MEMBER = "HRIRs/pp{}_HRIRs_measured.sofa"
# Person, the ear that both sides have, how much later the far ear hears than as it was measured, and the file's SHA-256
HEADS = (
    (62, "R", 1.008, "10e80b0b48c44d955d05611e7de8df562189d5fb5a5ecfc24b2b1ec9b366c082"),
    (89, "L", 1.006, "ba9b8ae0a433c53defb0145a0528145e8566507af286bf51055ffcffae8996cb"),
    (20, "L", 0.97, "03a9dc67c640740c2149cd523713c471b3a49da60865671f6cb1aff1879f576d"),
    (84, "R", 1.002, "e4763ca4986381a0a708fcf4052b1ce4736801ebdfe6100fb2125c1d855e7ff9"),
)
# The two heads, where the sound goes, and what follows "the first", "the second" and "no difference"
QUESTIONS = (
    (3, 4, 0, 1, 13, 23), (1, 3, 0, 2, 6, 9), (1, 3, 2, 3, 4, 5), (1, 4, 0, -1, -2, -1), (2, 3, 0, -1, -3, -3),
    (1, 3, 1, -1, -3, -1), (3, 4, 1, -3, 7, 8), (2, 3, 0, -2, -3, -1), (3, 4, 2, -3, -1, -3), (2, 3, 0, 10, 11, 12),
    (2, 3, 1, -2, -1, -1), (1, 3, 1, -1, -3, -3), (1, 3, 1, -1, -3, -1), (3, 4, 1, 14, 17, 20), (1, 4, 0, -1, 15, 16),
    (2, 3, 1, -2, -1, -2), (2, 3, 1, -2, -1, -1), (2, 4, 0, -2, 18, 19), (1, 4, 0, -2, -4, -4), (2, 4, 1, -2, -4, -2),
    (2, 3, 1, -2, 21, 22), (1, 4, 0, -1, -2, -2), (1, 4, 0, -1, -2, -2), (1, 4, 0, 24, 27, 30), (1, 3, 0, -1, 25, 26),
    (2, 3, 0, -1, -3, -3), (1, 3, 2, -1, -3, -1), (2, 3, 1, -2, 28, 29), (3, 4, 1, -1, -2, -2), (2, 3, 0, -2, -1, -2),
    (2, 3, 1, 31, 32, 33), (2, 3, 0, -2, -1, -2), (1, 3, 0, -1, -3, -1), (1, 2, 0, -1, -2, -1),
)
WAYS = ("FRONT", "AROUND", "UP")
HERE = pathlib.Path(__file__).resolve().parent
HEADER = """/*
 * Heads of people, from the HUTUBS HRTF database by Fabian Brinkmann, Manoj Dinakaran, Robert
 * Pelzer, Jan Joschka Wohlgemuth, Fabian Seipel and Stefan Weinzierl (Technische Universitaet
 * Berlin, 2019), https://doi.org/10.14279/depositonce-8487
 * CC BY 4.0, https://creativecommons.org/licenses/by/4.0/
 * Described in: F. Brinkmann, M. Dinakaran, R. Pelzer, P. Grosche, D. Voss and S. Weinzierl, "A
 * Cross-validated database of measured and simulated HRTFs including 3D head meshes and
 * anthropometric features", J. Audio Eng. Soc., 2019.
 *
 * Changed by Hades: {many} of its heads, one ear of each on both sides and in 39 directions, without
 * the colour that all of the directions share, as filters of minimum phase with the time apart, as
 * loud and with the same colour as the head of HadesHrir.h.
 *
 * What the left ear hears, at 48000 Hz and 16384 for one, in the order of DIRECTIONS (AEHead.h).
 * Made by tools/regress/kodi-host/audio/heads_bank.py of LibreELEC Hades: it is not edited here.
 */
#pragma once

#include "AEHeadGuide.h"

#include <array>
#include <cstdint>

namespace HADES::HEADS
{{
inline constexpr const char* kAbout = "HUTUBS, TU Berlin (CC BY 4.0)";

struct One
{{
  std::array<int32_t, 39> late; //!< after a speaker in front, in ten thousandths of a millisecond
  std::array<std::array<int16_t, {taps}>, 39> left;
}};
"""


def sha(path):
    with open(path, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def tool(kodi, folder):
    """heads_bank.cpp with the reader of that tree"""
    where = kodi / "xbmc/cores/AudioEngine/Utils"
    out = folder / "heads_bank"
    zlib, ffmpeg = os.environ.get("ZLIB"), os.environ.get("FFMPEG")
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-O2", "-ffp-contract=off", "-DTARGET_LINUX", "-DTARGET_POSIX",
                    "-I", kodi / "xbmc", *(part for lib in (zlib, ffmpeg) if lib for part in ("-isystem", f"{lib}/include")), HERE / "heads_bank.cpp",
                    where / "AEHdf.cpp", where / "AESofa.cpp", where / "AEHead.cpp", where / "AEListeningRoom.cpp", "-o", out,
                    f"{zlib}/lib/libz.a" if zlib else "-lz", f"{ffmpeg}/lib/libavutil.a" if ffmpeg else "-lavutil", "-lpthread"], check=True, stdout=sys.stderr)
    return out


def files(source, people, folder):
    """The measurements of those people: from the archive, once it is the one that it should be, or from a folder"""
    known = {one[0]: one[3] for one in HEADS}
    found = {}
    archive = None
    if not source.is_dir():
        if sha(source) != ARCHIVE:
            raise SystemExit(f"{source}: it is not the archive of HUTUBS that this was made with")
        archive = zipfile.ZipFile(source)
    for person in people:
        name = MEMBER.format(person)
        found[person] = folder / f"pp{person}.sofa"
        if archive:
            with archive.open(name) as member, open(found[person], "wb") as out:
                shutil.copyfileobj(member, out)
        else:
            shutil.copyfile(source / pathlib.PurePath(name).name, found[person])
        if person in known and sha(found[person]) != known[person]:
            raise SystemExit(f"{name}: it is not the one that this was made with")
    return found


def lines(numbers, indent):
    line = indent
    for number in numbers:
        if len(line) + len(number) + 2 > 100:
            yield line.rstrip()
            line = indent
        line += number + ", "
    yield line.rstrip()


def header(made):
    many = {4: "four", 5: "five", 6: "six"}[len(made)]
    out = [HEADER.format(many=many, taps=len(made[0][0]) - 1), "// clang-format off",
           f"inline constexpr std::array<One, {len(made)}> kHeads{{{{"]
    for rows in made:
        out += ["  {", "    {{", *lines([row[0] for row in rows], "      "), "    }},", "    {{"]
        for row in rows:
            out += ["      {{", *lines(row[1:], "        "), "      }},"]
        out += ["    }},", "  },"]
    out += ["}};", "", "// What is asked to find the one of somebody (AEHeadGuide.h)",
            f"inline constexpr std::array<AE::EARS::Question, {len(QUESTIONS)}> kQuestions{{{{"]
    out += [f"  {{{{{a}, {b}}}, AE::EARS::Way::{WAYS[way]}, {{{x}, {y}, {z}}}}}," for a, b, way, x, y, z in QUESTIONS]
    return "\n".join(out + ["}};", "// clang-format on", "} // namespace HADES::HEADS", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--kodi", type=pathlib.Path, required=True, metavar="TREE")
    parser.add_argument("--study", type=pathlib.Path, metavar="FOLDER")
    parser.add_argument("source", type=pathlib.Path, metavar="HRIRs.zip")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="heads-") as name:
        folder = pathlib.Path(name)
        make = tool(options.kodi, folder)
        if options.study:
            options.study.mkdir(exist_ok=True)
            all_of = files(options.source, range(1, 97), folder).values()
            subprocess.run([make, "ours", options.study], check=True)
            for what in ("measured", "plays"):
                subprocess.run([make, what, options.study, *all_of], check=True)
            return
        found = files(options.source, [one[0] for one in HEADS], folder)
        made = []
        for person, ear, size, _ in HEADS:
            text = subprocess.run([make, "head", found[person], ear, str(size)], check=True, capture_output=True, text=True).stdout
            made.append([row.split() for row in text.splitlines()])
        sys.stdout.write(header(made))


if __name__ == "__main__":
    main()
