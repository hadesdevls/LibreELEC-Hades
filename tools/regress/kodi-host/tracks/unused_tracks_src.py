# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# unused_tracks_src.py <Kodi tree> (3.1.1): where the code that unused_tracks_test.cpp tests is asked for, in the source:
# CVideoPlayer, when it opens, reads, changes and hides its streams, and CDVDDemuxFFmpeg, when it makes its streams, when
# it gives the packets that it read ahead, and the enhancement track of Dolby Vision, which follows its base. Prints FAIL
# lines and UNUSEDTRACKS-SRC PASSED or FAILED (n) last.
import os
import re
import sys

V = os.path.join(sys.argv[1], 'xbmc/cores/VideoPlayer')
fails = 0


def need(ok, text):
    global fails
    if not ok:
        fails += 1
        print('FAIL: ' + text)


def read(name):
    return open(os.path.join(V, name), encoding='utf-8').read()


def flat(text):
    return re.sub(r'\s+', ' ', text)


def body(src, start):
    a = src.find(start)
    b = src.find('\n}\n', a)
    return flat(src[a:b]) if 0 <= a < b and src.count(start) == 1 else ''


player = read('VideoPlayer.cpp')
ffmpeg = read('DVDDemuxers/DVDDemuxFFmpeg.cpp')
# (each function, and what it has to say once)
for src, start, want in (
        (player, 'bool CVideoPlayer::OpenDemuxStream(', 'm_subtitleTracks.ResetAll();'),
        (player, 'void CVideoPlayer::OpenDefaultStreams(', 'StopReadingUnusedStreams();'),
        (player, 'void CVideoPlayer::OpenDefaultStreams(', 'if (valid && !visible) LeaveHiddenSubtitle();'),
        (player, 'bool CVideoPlayer::ReadPacket(',
         'm_subtitleTracks.AllRead(); // (Hades: a demuxer that makes its streams again reads all) OpenDefaultStreams(false);'),
        (player, 'bool CVideoPlayer::ReadPacket(', 'if (PlaysFileStreams()) StopReadingUnusedStreams();'),
        (player, 'void CVideoPlayer::HandleMessages(', 'if (!isVisible) LeaveHiddenSubtitle();'),
        (player, 'void CVideoPlayer::AdaptForcedSubtitles(', 'if (!isVisible) LeaveHiddenSubtitle();'),
        (player, 'bool CVideoPlayer::ReadForcedInAudioLanguage(', 'ReopenSubtitleStream(read); LeaveHiddenSubtitle();'),
        (player, 'bool CVideoPlayer::OpenStream(CCurrentStream& current, int64_t demuxerId,',
         'm_pDemuxer->OpenStream(demuxerId, iStream); m_subtitleTracks.SetRead(demuxerId, iStream, true);'),
        (ffmpeg, 'void CDVDDemuxFFmpeg::Dispose(', 'm_unusedTracks.Reset(nullptr, m_discard);'),
        (ffmpeg, 'void CDVDDemuxFFmpeg::CreateStreams(', 'm_unusedTracks.Reset(m_pFormatContext, m_discard); DisposeStreams();'),
        (ffmpeg, 'bool CDVDDemuxFFmpeg::EnableStream(',
         'm_pFormatContext->streams[m_dvEnhancementIndex]->discard = m_unusedTracks.IsOff(iStreamId) ? AVDISCARD_ALL : m_discard;'),
        (ffmpeg, 'int CDVDDemuxFFmpeg::ReadFrame(', 'const bool unused = m_unusedTracks.IsOff(ahead->stream_index);')):
    need(body(src, start).count(want) == 1, start + '...): ' + want)
need(flat(player).count('SetEnableStream(m_CurrentSubtitle, false);') == 1,
     'a hidden subtitle stream is left by LeaveHiddenSubtitle() alone')
need('            UnusedTracks.h' in read('DVDDemuxers/CMakeLists.txt'), 'the header is listed in CMakeLists.txt')

print('UNUSEDTRACKS-SRC %s' % ('FAILED (%d)' % fails if fails else 'PASSED'))
sys.exit(1 if fails else 0)
