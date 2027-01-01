# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the join of two tracks: the two HEVC tracks of a transport stream that libavformat does not group are
# taken by their sizes (the larger one the base), whatever their stream numbers, instead of only at the numbers of a
# disc, 0x1011 the base and 0x1015 its enhancement layer (CDVLayerMerge::Find()).
FILE = 'xbmc/cores/VideoPlayer/DVDDemuxers/DVLayerMerge.cpp'
PAIRS = [
    ('  if (transport)\n  {\n    // a remux of a disc', '  if (false)\n  {\n    // a remux of a disc'),
    ('    if (transport && stream->id != DISC_BASE_LAYER', '    if (false && stream->id != DISC_BASE_LAYER'),
]
