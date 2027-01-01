#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# bluray_analysis_src_check.py <Kodi tree>: where and when Kodi tells FFmpeg of the streams of a Blu-ray before its
# analysis (BlurayAnalysis.h; bluray_analysis_test.cpp tests the rules themselves):
#   - CDVDDemuxFFmpeg::Open() calls TellBlurayStreams() for a Blu-ray inside the analysis block, before
#     avformat_find_stream_info();
#   - TellBlurayStreams() gives a PG stream its plane only where FFmpeg has no width for it, leaves a video stream
#     whose rate FFmpeg knows as it is, reads the start of the clip once, takes the playlist's rate and the format of
#     that stream (not of the main video), and gives the rate, r_frame_rate and avg_frame_rate both, only where
#     GiveRate() says so;
#   - CDVDInputStreamBluray::ReadClipStart() takes the clip under m_eventLock and reads the disc without it, and closes
#     the file; GetVideoStreamFormat() reads the play item under m_eventLock; libbluray's formats are the numbers
#     BlurayAnalysis.h reads (a static_assert).
# Prints "ok:" or "FAIL:" for each check, then BLURAY-ANALYSIS-SRC PASSED or FAILED (n).

import re
import sys

K = sys.argv[1]
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
    print('%s: %s' % ('ok' if ok else 'FAIL', what))


def read(path):
    with open(K + '/' + path, encoding='utf-8') as f:
        return f.read()


def body(text, signature):
    """the body of the function whose definition starts with this text, braces matched"""
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.find('{', at)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


demux = read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp')
open_ = body(demux, 'bool CDVDDemuxFFmpeg::Open(')
info = open_.find('if (m_streaminfo)\n  {')
call = open_.find('    if (isBluray)\n      TellBlurayStreams();\n')
analysis = open_.find('int iErr = avformat_find_stream_info(m_pFormatContext, NULL);')
check(open_.count('TellBlurayStreams();') == 1 and 0 <= info < call < analysis and
      '}' not in open_[info + len('if (m_streaminfo)\n  {'):call],
      'Open(): TellBlurayStreams() for a Blu-ray, in the analysis block, before avformat_find_stream_info()')

# At a join, video and enhancement time must use the very same conversion.
title = body(demux, 'void CDVDDemuxFFmpeg::ConvertBlurayTimestamps(')
guard = 'if (m_pkt.pkt.stream_index == m_dvBaseIndex && !m_dvLayerChecked)'
check(0 < title.find('const auto toTitle =') < title.find('packet->pts = toTitle(m_pkt.pkt.pts);') <
      title.find('packet->dts = toTitle(m_pkt.pkt.dts);') < title.find(guard) <
      title.find('m_dvLayerChecked = true;') <
      title.find('m_dvMerge.CheckLayerTime(&m_pkt.pkt, std::cref(toTitle));') and
      demux.count(guard) == 2 and
      0 < demux.find('ConvertBlurayTimestamps(pPacket, stream);') < demux.rfind(guard) <
      demux.rfind('m_dvMerge.CheckLayerTime(&m_pkt.pkt,'),
      "the title clock reaches both layers before the file-time fallback")

tell = body(demux, 'void CDVDDemuxFFmpeg::TellBlurayStreams()')
check(bool(tell), 'TellBlurayStreams() is there')
check('if (parameters->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE && parameters->width == 0 &&\n        plane.width > 0)'
      in tell, 'a PG stream gets its plane only where FFmpeg has no width for it')
check(re.search(r'\|\|\s*stream->r_frame_rate\.num > 0 \|\| stream->avg_frame_rate\.num > 0\)\n\s*continue;', tell)
      is not None, 'a video stream whose rate FFmpeg knows is left as it is')
check('if (!bluray->GetVideoStreamRate(stream->id, playlist.num, playlist.den))\n      continue;' in tell,
      "the playlist's rate of that stream, or nothing")
check('const int format = bluray->GetVideoStreamFormat(stream->id);' in tell and 'GetVideoStreamFormat(-1)' not in
      tell.replace('PgPlane(bluray->GetVideoStreamFormat(-1))', ''),
      'the format of that stream, not of the main video, for its rate')
check(tell.count('ReadClipStart(') == 1 and
      re.search(r'if \(!clipRead\)\n\s*\{\n\s*clip = bluray->ReadClipStart\(CLIP_START_BYTES\);\n\s*clipRead = true;',
                tell) is not None, 'the start of the clip is read once')
check('StartOfStream(clip.data(), clip.size(), stream->id, STREAM_START_BYTES)' in tell,
      "the start of that stream's PID")
given = re.search(r'if \(GiveRate\(format, playlist, header\)\)\n\s*\{\n\s*stream->r_frame_rate = '
                  r'stream->avg_frame_rate = AVRational\{playlist\.num, playlist\.den\};', tell)
check(given is not None and tell.count('r_frame_rate =') == 1 and tell.count('avg_frame_rate =') == 1,
      "r_frame_rate and avg_frame_rate are given the playlist's rate only where GiveRate() says so")

bluray = read('xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp')
# The same number of tracks can describe a different order after a seek or a join.
player = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
original = body(player, 'void CVideoPlayer::OpenDefaultStreams(bool reset)')
remember = body(bluray, 'void CDVDInputStreamBluray::TellUserChoice(')
check('if (!m_navmode)\n        m_directAudio = m_clip->audio_streams[number - 1];' in remember and
      'if (!m_navmode)\n        m_directPg = m_clip->pg_streams[number - 1];' in remember,
      'only tracks in a direct playlist can hold a disc selection')
event = body(bluray, 'void CDVDInputStreamBluray::ProcessEvent(')
choice = body(bluray, 'void CDVDInputStreamBluray::CheckDirectChoices(')
match = body(bluray, 'int CDVDInputStreamBluray::DirectTrackPid(')
check(0 < event.find('m_clip = &m_titleInfo->clips[m_event.param];') <
      event.find('CheckDirectChoices();') < event.find('if (m_audioStreamPending && !m_directAudio)') <
      event.find('if (m_pgStreamPending && !m_directPg)') and
      'if (number == 0 || !KODI::BLURAYJOIN::SameStream(*choice, streams[number - 1]))\n    return 0;' in match and
      'DirectTrackPid(m_directAudio, m_clip->audio_streams, m_clip->audio_stream_count) == 0' in choice and
      'DirectTrackPid(m_directPg, m_clip->pg_streams, m_clip->pg_stream_count) == 0' in choice and
      'if (!m_missingAudio)\n      m_missingAudio = m_directAudio;\n    m_directAudio.reset();' in choice and
      'if (!m_missingPg && m_userPgVisible)\n      m_missingPg = m_directPg;\n    m_directPg.reset();' in choice,
      'resolve disc selections again when the PID disappears or its attributes change')
check('if (m_directAudio)\n    {\n      m_audioStreamPending = true;\n      break;' in event and
      'if (m_directPg)\n    {\n      m_pgStreamPending = true;\n      break;' in event and
      'case BD_EVENT_PG_TEXTST:\n    if (m_directPg)\n      break;' in event,
      'defer both stream numbers and keep the chosen PG visibility')
tracks = body(bluray, 'void CDVDInputStreamBluray::GetDirectStreamPids(')
check('if (!m_clip || m_navmode)\n    return;' in tracks and
      'audio = DirectTrackPid(m_missingAudio ? m_missingAudio : m_directAudio,' in tracks and
      'if (m_userPgVisible)\n    subtitle = DirectTrackPid(m_missingPg ? m_missingPg : m_directPg,' in tracks and
      'if (noBlurayMenu && m_pDemuxer)' in original and
      '->GetDirectStreamPids(audioPid, subtitlePid);' in original and
      'if (m_subtitleFileKept ||' in original and
      'if (saved < 0 || pid < 0)\n      return saved;\n    if (pid > 0)' in original and
      'return -1;\n  };\n\n  // open audio stream' in original and
      'if (STREAM_SOURCE_MASK(track.source) != STREAM_SOURCE_DEMUX)' in original and
      'if (stream && stream->dvdNavId == pid)\n          return track.type_index;' in original and
      'trackIndex(StreamType::AUDIO, m_processInfo->GetVideoSettings().m_AudioStream, audioPid)' in original and
      'PredicateAudioFilter af(audioIndex, m_playerOptions.preferStereo);' in original and
      'StreamType::SUBTITLE, m_processInfo->GetVideoSettings().m_SubtitleStream, subtitlePid)' in original and
      'PredicateSubtitlePriority psp(as.language, subtitleIndex);' in original,
      'use the new demux index for a remembered track, never an external or hidden substitute')

check('m_missingAudio.reset();\n      m_missingPg.reset();' in event and
      player.count('->ForgetMissingTrack(BLURAY_AUDIO_STREAM);') == 1 and
      player.count('->ForgetMissingTrack(BLURAY_PG_TEXTST_STREAM);') == 1 and
      'if (!retry && m_pInputStream && m_pInputStream->IsStreamType(DVDSTREAM_TYPE_BLURAY))' in player,
      'clear missing tracks on a new playlist or an explicit track choice, not an audio retry')

clip = body(bluray, 'std::vector<uint8_t> CDVDInputStreamBluray::ReadClipStart(size_t size)')
lock = clip.find('std::unique_lock lock(m_eventLock);')
taken = clip.find('clip = m_clip->clip_id;')
closed = clip.find('\n  }\n', taken)
opened = clip.find('bd_open_file_dec(m_bd, path.c_str())')
check(0 <= lock < taken < closed < opened and clip.find('{', 1) < lock,
      'ReadClipStart(): the clip taken under m_eventLock, the disc read without it')
check('file->close(file);' in clip, 'ReadClipStart(): the file is closed')
fmt = body(bluray, 'int CDVDInputStreamBluray::GetVideoStreamFormat(int pid) const')
check('std::unique_lock lock(m_eventLock);' in fmt, 'GetVideoStreamFormat(): the play item read under m_eventLock')
check(re.search(r'static_assert\(BLURAY_VIDEO_FORMAT_480I == 1 && BLURAY_VIDEO_FORMAT_576I == 2 &&\s*'
                r'BLURAY_VIDEO_FORMAT_480P == 3 && BLURAY_VIDEO_FORMAT_1080I == 4 &&\s*'
                r'BLURAY_VIDEO_FORMAT_720P == 5 && BLURAY_VIDEO_FORMAT_1080P == 6 &&\s*'
                r'BLURAY_VIDEO_FORMAT_576P == 7 && BLURAY_VIDEO_FORMAT_2160P == 8,', bluray) is not None,
      "libbluray's formats are the numbers BlurayAnalysis.h reads")

print('BLURAY-ANALYSIS-SRC PASSED' if not fails else 'BLURAY-ANALYSIS-SRC FAILED (%d)' % fails)
sys.exit(1 if fails else 0)
