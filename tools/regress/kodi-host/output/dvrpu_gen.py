# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""What the decoder does with a Dolby Vision picture by its RPU, as DVDVideoCodecFFmpeg.cpp has it.
usage: dvrpu_gen.py <kodi tree> <out dir>"""
from pathlib import Path
import re
import sys

source = (Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp').read_text()
start = source.index('void CDVDVideoCodecFFmpeg::ComposeWithoutOwnMetadata(VideoPicture* picture)\n')
last = source.index('void CDVDVideoCodecFFmpeg::CheckNativeDVPicture(VideoPicture* picture)\n')
assert start < last
counts = re.findall(r'^constexpr unsigned int DV_(?:MISSING_RPU|RPU_BACK)\w* = \d+;\n', source, re.M)
assert len(counts) == 4, counts
(Path(sys.argv[2]) / 'dvrpu_methods.inc').write_text(''.join(counts) + '\n' +
                                                     source[start:source.index('\n}\n', last) + 3])
