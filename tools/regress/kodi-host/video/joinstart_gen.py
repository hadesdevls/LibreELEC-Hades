#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What a demuxer opened for a play item of a Blu-ray leaves out, cut out of Kodi for joinstart_test.cpp: where the input
began to read each play item (NavPlayItem()), which of them the streams were opened for, and the packet of before it."""
import sys
from pathlib import Path

root, out = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer', Path(sys.argv[2])
disc = (root / 'DVDInputStreams/DVDInputStreamBluray.cpp').read_text(encoding='utf-8')
demux = (root / 'DVDDemuxers/DVDDemuxFFmpeg.cpp').read_text(encoding='utf-8')


def function(s, head):
    assert s.count(head) == 1, (head, s.count(head))
    i = s.index(head)
    return s[i:s.index('\n}\n', i) + 3]


# asked of every packet, before anything is made of it
read = function(demux, 'DemuxPacket* CDVDDemuxFFmpeg::ReadInternal(bool keep)\n')
asked = ('        if (m_blurayItemInput && IsBeforeBlurayStart(stream))\n          bReturnEmpty = true;\n        else\n' in read and
         read.index('IsBeforeBlurayStart(stream)') < read.index('AllocateDemuxPacket(m_pkt.pkt.size)'))
(out / 'joinstart_cut.h').write_text(
    function(disc, 'std::optional<uint64_t> CDVDInputStreamBluray::GetPresentationStart(') +
    function(disc, 'std::optional<uint64_t> CDVDInputStreamBluray::GetOpenedStart(') +
    function(disc, 'void CDVDInputStreamBluray::NavPlayItem(uint32_t item)\n') +
    function(demux, 'uint64_t CDVDDemuxFFmpeg::BlurayPacketPos(') +
    function(demux, 'bool CDVDDemuxFFmpeg::IsBeforeBlurayStart(') +
    'constexpr bool ASKED = %s;\n' % str(asked).lower(), encoding='utf-8')
print('ok')
