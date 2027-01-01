#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""display_switch_gen.py <kodi tree> <folder>: what display_switch_test.cpp runs of Kodi: WinSystemGbmDisplaySwitch.cpp
without its includes (the status files of the outputs read from SYS), the functions of VideoPlayer.cpp that close the
film and open it again, and what the two headers declare for them."""
from pathlib import Path
import sys


def between(text, first, last, whole=True):
    """The lines from one to another, which is taken too (whole) or not"""
    if text.count(first) != 1:
        raise SystemExit('not there once: %r' % first)
    start = text.index(first)
    end = text.index(last, start)
    return text[start:end + (len(last) if whole else 0)]


tree, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])


def read(name):
    return (tree / name).read_text(encoding='utf-8')


def write(name, text):
    (out / name).write_text(text, encoding='utf-8', newline='\n')


steps = read('windowing/gbm/WinSystemGbmDisplaySwitch.cpp')
if steps.count('"/sys/class/drm/"') != 1:
    raise SystemExit('the folder of the status files is not there once')
write('display_switch_steps.inc', ''.join(
    line for line in steps.replace('"/sys/class/drm/"', 'SYS').splitlines(True) if not line.startswith('#include')))

window = read('windowing/gbm/WinSystemGbm.h')
write('display_switch_winsystem.h', (
    between(window, '  void SwitchDisplay() override;\n', '  void TickDisplaySwitch();\n') +
    between(window, '  void StepDisplaySwitch();\n', ' m_switchLabelNext{};\n') +
    between(window, '  std::vector<DRMOutput> SwitchOutputs(', '\n') +
    between(window, '  bool DisplaySwitching() const', '\n')).replace(' override;', ';'))

player = read('cores/VideoPlayer/VideoPlayer.h')
write('display_switch_player.h',
      between(player, '  bool LeaveDisplay() override;', '  void TakeDisplay() override; // (Hades)\n') +
      between(player, '  enum class DisplayLeave\n', '  void WaitForDisplay();\n'))
write('display_switch_player.inc',
      between(read('cores/VideoPlayer/VideoPlayer.cpp'), 'bool CVideoPlayer::LeaveDisplay()\n',
              'bool CVideoPlayer::IsRenderingVideo() const\n', False))
