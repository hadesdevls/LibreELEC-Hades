#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the video player does with the time of a packet, cut out of CVideoPlayerVideo::Process(), for
sharedtime_test.cpp."""
import sys
from pathlib import Path

tree, out = Path(sys.argv[1]), Path(sys.argv[2])
text = (tree / 'xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp').read_text(encoding='utf-8')


def cut(start, end):
    assert text.count(start) == 1, start
    i = text.index(start)
    return text[i:text.index(end, i)]


moved = cut('      // Hades: the first of two pictures that share a time\n', '      // After a flush, VideoPlayer drops')
wants = cut('                                        m_sharedTime.Follows() ?', ');\n')
taken = cut('      if (m_pVideoCodec->AddData(*pPacket))\n', '        // buffer packets so we can recover')
opened = cut('void CVideoPlayerVideo::OpenStream(CDVDStreamInfo& hint,', '\n}\n')
flushed = cut('pMsg->IsType(CDVDMsg::GENERAL_FLUSH)', 'pMsg->IsType(CDVDMsg::PLAYER_SETSPEED)')
(out / 'sharedtime_cut.h').write_text(
    'std::shared_ptr<CDVDMsgDemuxerPacket>* Player::Asks()\n{\n  return\n' + wants + ';\n}\n'
    'bool Player::Decode(DemuxPacket* pPacket)\n{\n' + moved + taken + '        return true;\n      }\n      return false;\n}\n'
    f'constexpr bool RESET_AT_OPEN = {str("m_sharedTime.Reset();" in opened).lower()};\n'
    f'constexpr bool RESET_AT_FLUSH = {str("m_sharedTime.Reset();" in flushed).lower()};\n',
    encoding='utf-8')
print('ok')
