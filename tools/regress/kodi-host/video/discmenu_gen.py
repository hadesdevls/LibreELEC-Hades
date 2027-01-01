#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""How the player and the input stream of a Blu-ray open the pages of an HDMV menu, cut out of Kodi, for
discmenu_test.cpp."""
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
code = (
    cut(P, 'KODI::BLURAYMENU::CMenuTimes::Playback CVideoPlayer::DiscMenuPlayback() const', 'bool CVideoPlayer::HasVideo() const') +
    'void CVideoPlayer::OnDiscNavResult(void* pData, int iMessage)\n{\n  switch (iMessage)\n  {\n' +
    cut(P, '    case BD_EVENT_HDMV_PAGE:\n', '    case BD_EVENT_PLAYLIST_STOP:') +
    '    default:\n      Told(pData, iMessage);\n  }\n}\n' +
    cut(B, 'void CDVDInputStreamBluray::OverlayClose()\n', 'void CDVDInputStreamBluray::OverlayInit(') +
    cut(B, 'bool CDVDInputStreamBluray::HoldMenuClose()\n', 'void CDVDInputStreamBluray::UserInput(') +
    'void CDVDInputStreamBluray::CloseCallback(const BD_OVERLAY* ov)\n{\n' +
    cut(B, '  if(ov == nullptr || ov->cmd == BD_OVERLAY_CLOSE)\n  {\n    if (ov != nullptr && ov->plane', '  if (ov->plane > 1)') + '}\n' +
    'void CDVDInputStreamBluray::ProcessEvent()\n{\n  switch (m_event.event)\n  {\n' +
    cut(B, '  case BD_EVENT_MENU:\n', '  case BD_EVENT_POPUP:') + '  }\n}\n')
code = code.replace('std::chrono::steady_clock::now()', 'Now()')
(out / 'discmenu_cut.h').write_text(code, encoding='utf-8')
(out / 'libbluray').mkdir(exist_ok=True)
(out / 'libbluray/bluray.h').write_text('#pragma once\n', encoding='utf-8')

# the timing is asked for before the first title starts, and a read tells its pages before what it returned is acted on
started = text[B].index('  if(bd_play(m_bd) <= 0)') if '  if(bd_play(m_bd) <= 0)' in text[B] else text[B].index('if(bd_play(m_bd) <= 0)')
assert text[B].index('bd_hdmv_set_menu_timing(m_bd, 1)') < started
read = cut(B, 'int CDVDInputStreamBluray::ReadDisc(', '\n}\n')
assert '        m_menuReading = true;\n        result = bd_read_ext(m_bd, buf, buf_size, &got);\n        m_menuReading = false;\n' in read
assert read.index('      TellMenuPages();\n') < read.index('/* Check for holding events */')
assert read.index('        WaitForMenuPages();\n') > read.index('lock.unlock();\n\n')
# what is drawn takes the place of the menu that ended, and a new title says itself whether it is a menu
flush = cut(B, 'void CDVDInputStreamBluray::OverlayFlush(int64_t pts)', '\n}\n')
assert flush.index('  m_menuCloseHeld = false;\n') < flush.index('BD_EVENT_MENU_OVERLAY')
assert '    m_menuEventHeld = false;' in cut(B, '  case BD_EVENT_TITLE:\n  {\n    CLog::Log(LOGDEBUG, "CDVDInputStreamBluray - BD_EVENT_TITLE', '    break;')
# the player: each turn of its loop, each packet once its times are the player's, the change of streams, a flush, a jump
s = text[P]
assert s.count('    OpenDiscMenuPages(false);\n') == 1
for stream in ('Audio', 'Video'):
    a = s.index('CheckContinuity(m_Current%s, pPacket);\n' % stream)
    assert a < s.index('m_menuTimes.Packet(m_offset_pts);', a) < s.index('UpdateTimestamps(m_Current%s, pPacket);' % stream, a)
wait = s.index('      if (!m_dvd.discJump && WaitForDiscMenuPages())\n')
assert s.index('          ShouldWaitForSync(std::chrono::steady_clock::now()))') < wait < s.index('m_pInputStream->NextStream();', wait)
assert s.index('        CloseStream(m_CurrentVideo, !jumped);') < s.index('        m_menuTimes.Reopened();')
assert s.count('  OpenAllDiscMenuPages();\n') == 4
assert '  OpenAllDiscMenuPages();\n' in cut(P, 'void CVideoPlayer::FlushBuffers(', '\n}\n')
assert '      OpenAllDiscMenuPages();\n' in cut(P, '    case BD_EVENT_SEEK:\n', '      break;\n    case BD_EVENT_AUDIO')
assert '  m_menuTimes.Clear();\n' in cut(P, 'bool CVideoPlayer::OpenInputStream()', '\n}\n')
# how far the disc was read: what a Java disc waits for, and the end of a menu
stamp = cut(P, '    case BD_EVENT_BDJ_PRESENTATION_STAMP:\n', '    case BD_EVENT_HDMV_PAGE:\n')
assert '      const double stamp = KODI::BLURAYMENU::ReadUpTo(m_CurrentVideo.dts, m_CurrentAudio.dts);\n' in stamp
assert '      m_menuTimes.Ended(KODI::BLURAYMENU::ReadUpTo(m_CurrentVideo.dts, m_CurrentAudio.dts));\n' in s
print('ok')
