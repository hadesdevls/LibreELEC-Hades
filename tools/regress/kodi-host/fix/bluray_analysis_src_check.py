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
