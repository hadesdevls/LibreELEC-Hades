#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The message queue of the player and the places where it seeks by itself, cut out of Kodi, for ownseek_test.cpp."""
import sys
from pathlib import Path

root, out = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer', Path(sys.argv[2])
text = {n: (root / n).read_text(encoding='utf-8')
        for n in ('VideoPlayer.cpp', 'DVDMessage.h', 'DVDMessageQueue.h', 'DVDMessageQueue.cpp')}


def cut(name, start, end=None, times=1):
    s = text[name]
    assert s.count(start) == times, (name, start, s.count(start))
    i = s.index(start)
    return s[i:s.index(end, i + len(start))] if end else s[i:]


P = 'VideoPlayer.cpp'
queue = (cut('DVDMessage.h', 'class CDVDMsgPlayerSeek :', 'class CDVDMsgPlayerSeekChapter') +
         cut('DVDMessageQueue.h', 'struct DVDMessageListItem') +
         cut('DVDMessageQueue.cpp', 'CDVDMessageQueue::CDVDMessageQueue(', 'CEvent& CDVDMessageQueue::PrepareMessageWait()') +
         cut('DVDMessageQueue.cpp', 'unsigned CDVDMessageQueue::GetPacketCount(', 'void CDVDMessageQueue::PutPlaybackRefresh(') +
         cut('DVDMessageQueue.cpp', 'bool CDVDMessageQueue::PutOwnSeek(', 'void CDVDMessageQueue::ConfirmInputWait()'))
stall = cut(P, 'if (m_CurrentAudio.id >= 0 && m_CurrentAudio.inited &&\n', '        }\n      }\n      // care for live streams')
catchup = cut(P, 'if (!demuxerCatchingUp &&\n', '        }\n      }\n    }\n  }\n')
back = cut(P, '        double iTime = m_VideoPlayerVideo->GetCurrentPts();\n        if (iTime == DVD_NOPTS_VALUE)\n',
           '      }\n\n      if (msg->IsOfDisc())\n')
skip = cut(P, 'bool CVideoPlayer::QueueAutoSceneSkip(', 'void CVideoPlayer::MarkCommBreakSkipped(')
skipped = cut(P, '        // (Hades: a seek asked for since seekPending() is made instead: this cut', '      }\n    }\n  }\n  else if')
broke = cut(P, '        // (Hades: a seek asked for since seekPending() is made instead)\n', '      }\n    }\n  }\n}\n')
seek = cut(P, 'pMsg->IsType(CDVDMsg::PLAYER_SEEK) &&\n', ')\n    {')
chapter = cut(P, 'pMsg->IsType(CDVDMsg::PLAYER_SEEK_CHAPTER) &&\n', ')\n    {')
# nobody else seeks by itself with a message that goes behind the ones that wait
own = text[P].count('PutOwnSeek(mode)')

(out / 'ownseek_queue.h').write_text(queue, encoding='utf-8')
(out / 'ownseek_cut.h').write_text(
    f'constexpr int OWN_SEEKS = {own};\n'
    'void CVideoPlayer::Stall(int videoLevel)\n{\n' + stall + '}\n'
    'void CVideoPlayer::CatchUp(double error, bool demuxerCatchingUp)\n{\n' + catchup + '}\n'
    'void CVideoPlayer::Back(int speed)\n{\n' + back + '}\n' + skip +
    'void CVideoPlayer::Cut(std::chrono::milliseconds seek)\n{\n' + skipped + '}\n'
    'void CVideoPlayer::Break(std::chrono::milliseconds seek)\n{\n' + broke + '}\n'
    'bool CVideoPlayer::Makes(const std::shared_ptr<CDVDMsg>& pMsg)\n{\n  return (' + seek + ') ||\n (' + chapter + ');\n}\n',
    encoding='utf-8')
print('ok')
