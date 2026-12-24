#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""m9_src.py <kodi tree>: the steps of the tree that m9rate_test.cpp transcribes, checked in the source, so that the
test reads a file as Kodi does: the rule of the rate of a video stream (BlurayVc1Rate.h, its codecs, the declared rate
put back where a file of MPEG-TS is opened again, and where AddStream() takes it: after the average of Matroska, for
the codecs, containers and field orders that Looked() says, and before the stream's rate is set); the second opening
of a transport stream (analysed for half a second where it is not a disc's, its video extradata dropped, the
parameters of the analysis put back before the streams are made); a change of program making the streams again; the
soft telecine not looked for in a transport stream; the player doubling the rate of an interlaced stream for the
mode it chooses as the file opens; the renderer configured with 50 for 25 and 59.94 for 29.97 where the picture is
interlaced; and a mode at twice the configured rate kept. One line per check, "ok: <check>" or "FAIL: <check>: <why>",
then ALL PASSED or FAILED (n). Each mutant of mutants.py that names this check takes one step out, and the check of
that step must fail."""
import re
import sys

K = sys.argv[1]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def read(rel):
    # (without the comments: what is checked is code)
    return re.sub(r'//[^\n]*', '', open('%s/%s' % (K, rel), encoding='utf-8').read())


def body(text, head):
    """the body of the function whose definition starts with head: from its { to the } that closes it"""
    i = text.find(head)
    if i < 0:
        return ''
    i = text.index('{', i)
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return ''


def ordered(text, patterns):
    """whether the patterns are found in text in this order"""
    at = 0
    for p in patterns:
        m = re.compile(p).search(text, at)
        if not m:
            return False
        at = m.end()
    return True


D = 'xbmc/cores/VideoPlayer/DVDDemuxers/'
dmx = read(D + 'DVDDemuxFFmpeg.cpp')
codecOf = body(dmx, 'KODI::BLURAYVC1::Codec FieldRateCodecOf(AVCodecID codec)')
restore = body(dmx, 'void CDVDDemuxFFmpeg::RestoreProbedStreamParameters()')
add = body(dmx, 'CDemuxStream* CDVDDemuxFFmpeg::AddStream(int streamIdx)')
openf = body(dmx, 'bool CDVDDemuxFFmpeg::Open(const std::shared_ptr<CDVDInputStream>& pInput, bool fileinfo)')
readf = body(dmx, 'DemuxPacket* CDVDDemuxFFmpeg::ReadInternal(bool keep)')
telecine = body(dmx, 'void CDVDDemuxFFmpeg::PrefetchForSoftTelecine()')

# the rule of the rate
check('header-included', '#include "BlurayVc1Rate.h"' in dmx, 'DVDDemuxFFmpeg.cpp does not include BlurayVc1Rate.h')
check('codecs', ordered(codecOf, [r'case AV_CODEC_ID_VC1:\s+return KODI::BLURAYVC1::Codec::VC1;',
                                  r'case AV_CODEC_ID_H264:\s+return KODI::BLURAYVC1::Codec::H264;',
                                  r'case AV_CODEC_ID_MPEG2VIDEO:\s+return KODI::BLURAYVC1::Codec::MPEG2;',
                                  r'default:\s+return KODI::BLURAYVC1::Codec::OTHER;']) and
      codecOf.count('case ') == 3,
      'FieldRateCodecOf() does not give VC-1, H.264 and MPEG-2 video their codec of BlurayVc1Rate.h, and any '
      'other none')
check('declared-rate-put-back',
      re.search(r'if \(KODI::BLURAYVC1::DeclaredRateKept\(FieldRateCodecOf\(cur->codec_id\)\) &&\s+'
                r'\(cur->framerate\.num == 0 \|\| cur->framerate\.den == 0\)\)\s+'
                r'cur->framerate = probed->framerate;', restore) is not None,
      'the second opening does not put back the rate that the header declares where DeclaredRateKept() says')
check('rates-put-back',
      re.search(r'if \(cur->field_order == AV_FIELD_UNKNOWN\)\s+cur->field_order = probed->field_order;',
                restore) is not None and
      re.search(r'if \(st->r_frame_rate\.num == 0 \|\| st->r_frame_rate\.den == 0\)\s+'
                r'st->r_frame_rate = it->second\.rFrameRate;', restore) is not None and
      re.search(r'if \(st->avg_frame_rate\.num == 0 \|\| st->avg_frame_rate\.den == 0\)\s+'
                r'st->avg_frame_rate = it->second\.avgFrameRate;', restore) is not None,
      'the second opening does not put back the field order, r_frame_rate and the average where it does not know them')
check('rate-of-the-stream', ordered(add, [
    r'AVRational frameRate = av_guess_frame_rate\(m_pFormatContext, pStream, nullptr\);',
    r'if \(m_bMatroska && pStream->avg_frame_rate\.num > 0 && pStream->avg_frame_rate\.den > 0\)\s+'
    r'frameRate = pStream->avg_frame_rate;',
    r'const KODI::BLURAYVC1::Codec fieldRateCodec = FieldRateCodecOf\(pStream->codecpar->codec_id\);',
    r'if \(by && KODI::BLURAYVC1::IsFieldRate\(\s+\{frameRate\.num, frameRate\.den\},\s+'
    r'\{pStream->avg_frame_rate\.num, pStream->avg_frame_rate\.den\},\s+\{declared\.num, declared\.den\}, stated\)\)',
    r'frameRate = declared;',
    r'if \(frameRate\.num > 0 && frameRate\.den > 0\)\s+\{\s+st->iFpsRate = frameRate\.num;\s+'
    r'st->iFpsScale = frameRate\.den;',
    r'st->interlaced = pStream->codecpar->field_order == AV_FIELD_TT \|\|\s+'
    r'pStream->codecpar->field_order == AV_FIELD_BB \|\|\s+pStream->codecpar->field_order == AV_FIELD_TB \|\|\s+'
    r'pStream->codecpar->field_order == AV_FIELD_BT;']),
      'AddStream() does not take FFmpeg\'s rate, the average of Matroska, then the declared rate where '
      'IsFieldRate() says, before it sets the rate of the stream and whether it is interlaced')
check('looked', ordered(add, [
    r'disc = m_pInput->IsStreamType\(DVDSTREAM_TYPE_BLURAY\);',
    r'const bool transportStream = KODI::BLURAYVC1::IsTransportStream\(\s+'
    r'm_pFormatContext->iformat \? m_pFormatContext->iformat->name : nullptr\);',
    r'const AVFieldOrder fieldOrder = pStream->codecpar->field_order;',
    r'if \(KODI::BLURAYVC1::Looked\(fieldRateCodec, disc, transportStream,\s+'
    r'fieldOrder == AV_FIELD_TT \|\| fieldOrder == AV_FIELD_BB \|\|\s+'
    r'fieldOrder == AV_FIELD_TB \|\| fieldOrder == AV_FIELD_BT\)\)',
    r'const AVRational declared = pStream->codecpar->framerate;',
    r'if \(!disc && transportStream\)\s+\{\s+stated = \{declared\.num, declared\.den\};']),
      'AddStream() does not ask Looked() with the disc, the container and the field order, or a file of MPEG-TS '
      'that is not a disc\'s does not take its own declared rate as the stated one')

# the second opening of a transport stream
check('transport-stream-opened-again', ordered(openf, [
    r'if \(isMpegTsWithStreams && !url\.IsProtocol\("tcp"\) && !fileinfo && !isBluray && !noParse &&\s+'
    r'!forceFullAnalysis\)\s+\{\s+av_opt_set_int\(m_pFormatContext, "analyzeduration", 500000, 0\);\s+'
    r'm_checkTransportStream = true;\s+skipCreateStreams = true;',
    r'if \(m_checkTransportStream\)\s+\{\s+ResetVideoStreams\(\);\s+\}',
    r'else if \(!noParse\)\s+\{\s+m_program = 0;\s+m_checkTransportStream = true;\s+skipCreateStreams = true;',
    r'RestoreProbedStreamParameters\(\);\s+if \(!skipCreateStreams \|\| m_pFormatContext->nb_programs > 0\)',
    r'if \(m_checkTransportStream && m_streaminfo\)\s+\{\s+int64_t duration = m_pFormatContext->duration;\s+'
    r'SaveProbedStreamParameters\(\);\s+std::shared_ptr<CDVDInputStream> pInputStream = m_pInput;\s+Dispose\(\);\s+'
    r'm_reopen = true;\s+const bool opened = Open\(pInputStream, false\);']),
      'Open() does not analyse a transport stream that is not a disc\'s for half a second, drop its video '
      'extradata, open it again without analysis and put back what the analysis found before the streams are made')
check('program-change', re.search(r'ParsePacket\(&m_pkt\.pkt\);\s+if \(IsProgramChange\(\)\)\s+\{[^}]*'
                                  r'CreateStreams\(m_program\);', readf) is not None,
      'ReadInternal() does not make the streams again at a change of program')
check('no-soft-telecine-in-a-transport-stream',
      re.search(r'm_pInput->IsRealtime\(\) \|\| m_checkTransportStream \|\| !m_prefetched\.empty\(\)\)\s+return;',
                telecine) is not None,
      'PrefetchForSoftTelecine() may read a transport stream ahead')

# the player
vp = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
check('player-doubles-an-interlaced-stream',
      re.search(r'if \(m_CurrentVideo\.id < 0 && m_playerOptions\.fullscreen &&[^{]*\{[^{}]*\{\s+'
                r'const double framerate = DVD_TIME_BASE / CDVDCodecUtils::NormalizeFrameduration\(\s+'
                r'\(double\)DVD_TIME_BASE \* hint\.fpsscale /\s+\(hint\.fpsrate \* \(hint\.interlaced \? 2 : 1\)\)\);\s+'
                r'RESOLUTION res = CResolutionUtils::ChooseBestResolution\(\s+static_cast<float>\(framerate\)', vp)
      is not None,
      'OpenVideoStream() does not choose the mode of the first video stream at its rate, doubled where it is '
      'interlaced')
vpv = read('xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp')
check('renderer-configured-for-fields',
      re.search(r'const auto \[decodedInterlaced, stereoChanged\] = m_processInfo\.GetPictureFlags\(pPicture->stereoMode\);\s+'
                r'double config_framerate = m_bFpsInvalid \? 0\.0 : m_fFrameRate;\s+'
                r'if \(decodedInterlaced && !m_filmCadence\)\s+\{\s+'
                r'if \(MathUtils::FloatEquals\(config_framerate, 25\.0, 0\.02\)\)\s+config_framerate = 50\.0;\s+'
                r'else if \(MathUtils::FloatEquals\(config_framerate, 29\.97, 0\.02\)\)\s+config_framerate = 59\.94;\s+\}',
                vpv) is not None,
      'OutputPicture() does not configure the renderer with 50 for 25 and 59.94 for 29.97 where the picture is '
      'interlaced')
rm = read('xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp')
# (a 48 Hz mode made for "Try 48 Hz on this display" is not kept, where the tree has it: its own stage checks that)
check('mode-at-twice-the-rate-kept',
      re.search(r'if \(m_fileModeChosen && res != current(?: && !CDisplaySettings::IsDoubled\(current\))?\)\s+'
                r'\{[^}]*'
                r'now\.iScreenWidth == next\.iScreenWidth && now\.iScreenHeight == next\.iScreenHeight &&\s+'
                r'\(now\.dwFlags & D3DPRESENTFLAG_MODEMASK\) == \(next\.dwFlags & D3DPRESENTFLAG_MODEMASK\) &&\s+'
                r'MathUtils::FloatEquals\(now\.fRefreshRate, fps \* 2, 0\.01f\)\)\s+\{\s+CLog::Log\([^;]*;\s+'
                r'res = current;', rm)
      is not None,
      'UpdateResolution() does not keep the mode of the file where its rate is twice the configured one')

print('ALL PASSED' if fails == 0 else 'FAILED (%d)' % fails)
sys.exit(1 if fails else 0)
