# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the join of two tracks: the two tracks of a transport stream at the stream numbers of a disc that
# libavformat does not group are joined as a verified pair, before their packets show it (CDVLayerMerge::Find()).
FILE = 'xbmc/cores/VideoPlayer/DVDDemuxers/DVLayerMerge.cpp'
PAIRS = [
    ('  layers.decodingTimes = transport;\n  layers.verified = false;\n',
     '  layers.decodingTimes = transport;\n  layers.verified = transport;\n'),
]
