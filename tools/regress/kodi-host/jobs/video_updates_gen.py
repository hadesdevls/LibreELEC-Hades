# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Take the pending updates of the video list from the tree, for video_updates_test.cpp."""

from pathlib import Path
import sys


def between(text, first, last):
    if text.count(first) != 1:
        raise ValueError(first)
    start = text.index(first)
    return text[start:text.index(last, start)]


def main(tree, output):
    videos = tree / 'xbmc/video/windows'
    header = (videos / 'GUIWindowVideoBase.h').read_text(encoding='utf-8')
    source = (videos / 'GUIWindowVideoBase.cpp').read_text(encoding='utf-8')
    media = (tree / 'xbmc/windows/GUIMediaWindow.cpp').read_text(encoding='utf-8')
    if media.count('RefreshThumbs(std::static_pointer_cast<CFileItem>(message.GetItem()).get());') != 1:
        raise ValueError('the call of RefreshThumbs()')
    parts = {
        'members.inc': between(header, '  struct VideoUpdates\n', '  void RestartThumbLoader();'),
        'ready.inc': between(source, 'case GUI_MSG_VIDEO_ITEMS_READY:', '  case GUI_MSG_WINDOW_DEINIT:'),
        'notify.inc': between(source, 'case GUI_MSG_NOTIFY_ALL:', '    case GUI_MSG_PLAYBACK_AVSTARTED:'),
        'refresh.inc': between(media, 'void CGUIMediaWindow::RefreshThumbs(', 'bool CGUIMediaWindow::OnMessage('),
        'updates.inc': between(source, 'CGUIWindowVideoBase::VideoUpdates::VideoUpdates(', 'bool CGUIWindowVideoBase::OnAction('),
    }
    for name, text in parts.items():
        (output / name).write_text(text, encoding='utf-8')


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:]))
