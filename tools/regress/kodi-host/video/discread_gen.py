#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The read of a Blu-ray with menus (CDVDInputStreamBluray::ReadDisc()), its wait for the picture and the player's side
of it, cut out of Kodi for discread_test.cpp."""
import sys
from pathlib import Path

s = (Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp').read_text(encoding='utf-8')
player = (Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/VideoPlayer.cpp').read_text(encoding='utf-8')


def cut(text, head, end='\n}\n'):
    assert text.count(head) == 1, head
    i = text.index(head)
    return text[i:text.index(end, i) + len(end)]


(Path(sys.argv[2]) / 'discread_cut.h').write_text(
    cut(s, 'int CDVDInputStreamBluray::ReadDisc(') + cut(s, 'void CDVDInputStreamBluray::WaitForBdjPresentation('),
    encoding='utf-8')
(Path(sys.argv[2]) / 'discread_player_cut.h').write_text(
    cut(player, 'void CVideoPlayer::ReleaseBdjPresented(') + cut(player, 'bool CVideoPlayer::IsDiscReadInTheWay(') +
    cut(player, 'void CVideoPlayer::ReleaseAllBdjPresented('), encoding='utf-8')
(Path(sys.argv[2]) / 'discread_events_cut.h').write_text(
    cut(player, '    case BD_EVENT_IDLE:\n', '      break;\n'), encoding='utf-8')
print('ok')
