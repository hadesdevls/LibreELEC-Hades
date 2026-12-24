#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract from CFFmpegImage the conversion of a picture's ICC profile and the canvas of its tiles.

usage: photoicc_gen.py <tree> <folder>"""

from pathlib import Path
import sys


def main(tree, output):
    text = (tree / 'xbmc/guilib/FFmpegImage.cpp').read_text(encoding='utf-8')
    start = text.index('AVFrame* AllocCanvas(')
    canvas = text[start:text.index('\n}\n', start) + 3]
    start = text.index('// ICC profiles come from any image Kodi loads')
    convert = text[start:text.index('\n#endif\n} // namespace', start)]
    (output / 'photoicc.inc').write_text(canvas + '\n' + convert + '\n', encoding='utf-8')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
