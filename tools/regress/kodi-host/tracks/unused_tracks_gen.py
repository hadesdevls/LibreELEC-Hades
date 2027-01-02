# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# unused_tracks_gen.py <Kodi tree> <dir> (3.1.1): for unused_tracks_test.cpp, the code as it is: how CDemuxMultiSource
# reads a video and the files beside it, the inputs that count for its end, and what the player asks of the streams that
# nobody plays (multi.inc, inputs.inc, player.inc).
import os
import sys

K, D = sys.argv[1], sys.argv[2]
V = os.path.join(K, 'xbmc/cores/VideoPlayer')


def read(name):
    return open(os.path.join(V, name), encoding='utf-8').read()


def cut(src, start):
    a = src.find(start)
    b = src.find('\n}\n', a)
    if a < 0 or b < 0 or src.count(start) != 1:
        sys.exit('unused_tracks_gen: not found once: ' + start)
    return src[a:b + 3] + '\n'


def write(name, parts):
    open(os.path.join(D, name), 'w', encoding='utf-8').write('\n'.join(parts))


multi = read('DVDDemuxers/DemuxMultiSource.cpp')
write('multi.inc', [cut(multi, s) for s in (
    'bool CDemuxMultiSource::EnableStream(', 'DemuxPtr CDemuxMultiSource::VideoDemuxer(',
    'bool CDemuxMultiSource::IsUnused(', 'void CDemuxMultiSource::TakeBackUsed(', 'DemuxPacket* CDemuxMultiSource::Read(',
    'bool CDemuxMultiSource::SeekTime(', 'bool CDemuxMultiSource::CanSeek(')])
source = read('DVDInputStreams/InputStreamMultiSource.cpp')
write('inputs.inc', [cut(source, s) for s in (
    'bool CInputStreamMultiSource::IsEOF(', 'CDVDInputStream::ENextStream CInputStreamMultiSource::NextStream(')])
player = read('VideoPlayer.cpp')
write('player.inc', [cut(player, s) for s in (
    'bool CVideoPlayer::PlaysFileStreams(', 'void CVideoPlayer::StopReadingUnusedStreams(',
    'void CVideoPlayer::SetEnableStream(', 'void CVideoPlayer::LeaveHiddenSubtitle(')])
