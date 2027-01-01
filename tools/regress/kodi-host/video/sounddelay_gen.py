#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The start of the clock after a jump, cut out of CVideoPlayer::HandlePlaySpeed(), for sounddelay_test.cpp."""
import sys
from pathlib import Path

tree, out = Path(sys.argv[1]), Path(sys.argv[2])
text = (tree / 'xbmc/cores/VideoPlayer/VideoPlayer.cpp').read_text(encoding='utf-8')


def cut(start, end):
    assert text.count(start) == 1, start
    i = text.index(start)
    return text[i:text.index(end, i)]


clock = cut('      double clock = 0;\n      // Hades: the clock with which', '      m_syncStartPtsWait.reset();\n')
flush = cut('  double startpts;\n  if (accurate)\n', '  m_SpeedState.Reset(pts);\n')
sound = cut('  m_CurrentAudio.startpts =\n', '  m_CurrentAudio.packets = 0;\n')
picture = cut('  m_CurrentVideo.startpts    = startpts;\n', '  m_CurrentVideo.packets = 0;\n')
(out / 'sounddelay_cut.h').write_text(
    'double Player::StartClock()\n{\n' + clock + '      return clock;\n}\n'
    'void Player::Flush(double pts, bool accurate, bool overCut)\n{\n' + flush + sound + picture + '}\n',
    encoding='utf-8')

# who jumps over what is not to be shown says so, and nobody else does
skip = cut('bool CVideoPlayer::QueueAutoSceneSkip(', '\n}\n')
assert 'mode.overCut = true;' in skip, 'the automatic jump over a cut does not say what it is'
assert text.count('overCut = true;') == 2 and text.count('FlushBuffers(start, accurate, msg.GetSync(), overCut);') == 1
print('ok')
