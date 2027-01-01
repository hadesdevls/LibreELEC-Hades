# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# forcedonly_gen.py <Kodi tree> <dir>: for forcedonly_test.cpp, the code of the player as it is: which subtitle streams
# the settings let show and in which order, the one that "Forced only" shows (VideoPlayer.cpp, ForcedOnlySubtitles.h),
# and the number of a disc's stream chosen while the disc waited (DVDInputStreamBluray.cpp).
import os
import re
import sys

K, D = sys.argv[1], sys.argv[2]
vp = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayer.cpp'), encoding='utf-8').read()
bd = open(os.path.join(K, 'xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp'), encoding='utf-8').read()
vh = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayer.h'), encoding='utf-8').read()


def cut(src, start, end):
    a = src.find(start)
    b = src.find(end, a)
    if a < 0 or b < 0 or src.count(start) != 1:
        sys.exit('forcedonly_gen: not found once: ' + start)
    return src[a:b + len(end)] + '\n'


out = [cut(vp, 'bool IsKnownLanguage(', '\n}\n'),
       cut(vp, '#define PREDICATE_RETURN(', '} while(0)\n'),
       cut(vp, 'class PredicateSubtitleFilter\n', '\n};\n'),
       cut(vp, 'class PredicateSubtitlePriority\n', '\n};\n'),
       cut(vp, 'int ForcedOnlyStream(', '\n}\n')]
open(os.path.join(D, 'player.inc'), 'w', encoding='utf-8').write('\n'.join(out))

# where the player asks for it: the streams opened at the start, and an audio changed by the viewer
start = cut(vp, 'void CVideoPlayer::OpenDefaultStreams(', '\n}\n')
adapt = cut(vp, 'void CVideoPlayer::AdaptForcedSubtitles(', '\n}\n')
show = cut(vp, 'bool CVideoPlayer::ShowForcedOnly(', '\n}\n')
flat = lambda s: re.sub(r'\s+', ' ', s)
for text, want in (
        (start, 'std::rotate(subtitles.begin(), subtitles.begin() + forcedOnly, subtitles.begin() + forcedOnly + 1);'),
        (start, 'if (!psp.relevant(stream) && !(forcedOnly >= 0 && &stream == &subtitles.front())) visible = false;'),
        (start, 'm_processInfo->GetVideoSettings().m_AudioStream >= 0) : -1;'),
        (adapt, 'if (ShowForcedOnly()) return;'),
        (show, 'if (!vs.m_SubtitleOn || !vs.m_isDefaultVideoSettings.value_or(true)) return false;'),
        (show, 'const int at = ForcedOnlyStream(streams, psp, as.language, true); if (at < 0) return false;'),
        (show, '|| PlaysBlurayMenus()) return false;')):
    if want not in flat(text):
        sys.exit('forcedonly_gen: the player does not: ' + want)

strip = lambda s: s.replace('CDVDInputStreamBluray::', '')
open(os.path.join(D, 'disc.inc'), 'w', encoding='utf-8').write(
    strip(cut(bd, 'int CDVDInputStreamBluray::StreamNumberOf(', '\n}\n')) +
    strip(cut(bd, 'int CDVDInputStreamBluray::ChosenNumber(', '\n}\n')))
if len(re.findall(r'const int number =\s+ChosenNumber\(', bd)) != 2:
    sys.exit('forcedonly_gen: the disc is not told by the language chosen')
