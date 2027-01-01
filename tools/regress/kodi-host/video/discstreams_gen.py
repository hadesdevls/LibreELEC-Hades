# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# discstreams_gen.py <Kodi tree> <dir>: for discstreams_test.cpp, the code of the player as it is that decides which audio
# and subtitle a Blu-ray plays: as its first streams open, packet after packet, and as the disc goes on to its next stream.
import os
import sys

K, D = sys.argv[1], sys.argv[2]
vp = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayer.cpp'), encoding='utf-8').read()


def cut(start, end, keep_end=True):
    a = vp.find(start)
    b = vp.find(end, a)
    if a < 0 or b < 0 or vp.count(start) != 1:
        sys.exit('discstreams_gen: not found once: ' + start)
    return vp[a:b + (len(end) if keep_end else 0)] + '\n'


def put(name, *parts):
    with open(os.path.join(D, name), 'w', encoding='utf-8') as f:
        f.write('\n'.join(parts))


put('file.inc', cut('bool IsSubtitleFile(', '\n}\n'))
put('player.inc',
    cut('bool CVideoPlayer::PlaysBlurayMenus() const', '\n}\n'),
    cut('void CVideoPlayer::OpenSubtitleFileOfDisc()', '\n}\n'),
    # the default streams of anything else are the test's own
    cut('void CVideoPlayer::OpenDefaultStreams(bool reset)\n', '\n  bool valid;\n', False) + '  OpenByPreference(noBlurayMenu, reset);\n}\n',
    cut('bool CVideoPlayer::IsBetterStream(', '\n}\n'),
    cut('void CVideoPlayer::ReopenSubtitleFileKept()', '\n}\n'),
    'void CVideoPlayer::NextStream()\n{\n' +
    cut('        m_subtitleFileKept.reset();\n        if (m_pInputStream->', '        m_CurrentSubtitle.Clear();\n') + '}\n')
# and the order of the loop: the next stream's own, then the file that was shown
loop = cut('      if (!m_pInputStream->IsStreamType(DVDSTREAM_TYPE_PVRMANAGER) ||\n', '      UpdatePlayState(0);\n')
if not 0 < loop.find('OpenDefaultStreams();') < loop.find('ReopenSubtitleFileKept();'):
    sys.exit('discstreams_gen: the loop does not show the subtitle file again after the default streams')
if vp.count('  m_subtitleFileOfDiscDue = true; // (Hades)\n') != 1:
    sys.exit('discstreams_gen: a new file does not look for the subtitle file of its disc')
