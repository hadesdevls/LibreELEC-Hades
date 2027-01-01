#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the player and the input stream of a Blu-ray do with a pause, cut out of Kodi, for discpause_test.cpp."""
import sys
from pathlib import Path

root, out = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer', Path(sys.argv[2])
text = {n: (root / n).read_text(encoding='utf-8')
        for n in ('VideoPlayer.cpp', 'DVDInputStreams/DVDInputStreamBluray.cpp')}


def cut(name, start, end, times=1):
    s = text[name]
    assert s.count(start) == times, (name, start, s.count(start))
    i = s.index(start)
    return s[i:s.index(end, i + len(start))]


P, B = text
(out / 'discpause_cut.h').write_text(
    cut(P, 'void CVideoPlayer::FollowDiscPause()', 'bool CVideoPlayer::CanPause() const') +
    'void CVideoPlayer::Speed(const CDVDMsgPlayerSetSpeed* msg, int speed)\n{\n' +
    cut(P, '        m_discPip->SetSpeed(speed, isTempoSpeed);\n', '    }\n').split('\n', 1)[1] + '}\n'
    'void CVideoPlayer::OnDiscNavResult(void* pData, int iMessage)\n{\n  switch (iMessage)\n  {\n' +
    cut(P, '    case BD_EVENT_BDJ_PAUSE: // (Hades)\n', '    case BD_EVENT_MENU_ERROR:') + '  }\n}\n' +
    cut(B, 'bool CDVDInputStreamBluray::TellPaused(bool paused)', 'bool CDVDInputStreamBluray::IsReaderEvent('),
    encoding='utf-8')
# every key of the viewer to the disc is told, before the disc has it
ask = cut(B, 'bool CDVDInputStreamBluray::AskDisc(', '\n}\n')
assert 0 < ask.index('OnDiscNavResult(nullptr, BD_EVENT_BDJ_PAUSE)') < ask.index('if (ask())')
assert text[B].count('bd_user_input(') == text[B].count('AskDisc([this] { return bd_user_input(') + \
    text[B].count('AskDisc([this, vk] { return bd_user_input(')
# and each read takes first what a pause took
read = cut(B, 'int CDVDInputStreamBluray::ReadDisc(', 'bd_read_ext(')
assert '|| (!m_taken.empty() && NextEvent())' in read
print('ok')
