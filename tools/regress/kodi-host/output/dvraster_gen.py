# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""The choice of the mode of native output, as Resolution.cpp has it. usage: dvraster_gen.py <kodi tree> <out dir>"""
from pathlib import Path
import sys

source = (Path(sys.argv[1]) / 'xbmc/windowing/Resolution.cpp').read_text()


def function(head):
    start = source.index(head)
    return source[start:source.index('\n}\n', start) + 3]


(Path(sys.argv[2]) / 'dvraster_methods.inc').write_text(
    function('bool CResolutionUtils::IsDVTransportResolution(RESOLUTION resolution)\n') + '\n' +
    function('bool CResolutionUtils::FindDVTransportResolution(float refresh, bool useWhitelist,\n') + '\n' +
    function('void CResolutionUtils::TakeDVTiming(RESOLUTION& resolution)\n'))
