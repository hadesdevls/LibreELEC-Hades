# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# forcedstandin_src.py <Kodi tree> (2.0): in the source, the forced objects of the picture subtitle stream in the
# language of the audio with the subtitles hidden (ForcedSubtitleStandIn.h, as forcedstandin_test.cpp tests it) where
# CVideoPlayer decides what is read hidden: the streams chosen at the start, with the default settings, before
# Kodi's rule closes the one chosen; the subtitles turned off, where none stands in already, before that rule; the
# audio changed, with the subtitles hidden, after Kodi's forced streams; the stream chosen coming back when the
# subtitles are shown and forgotten when the user chooses one or a forced stream of the new audio takes its place;
# the player reporting the stream chosen while another stands in. The stand-in: neither on a DVD nor with a
# Blu-ray's menus; the predicates of the test (picture streams, of a source the player reads itself; the audio's
# language as Kodi's rule compares it, CLanguageTag::Matches()) in the player's order; the disc told; left hidden in
# the demuxer as Kodi leaves a hidden stream. And the header in the build.
# Prints FAIL lines and FORCEDSTANDIN-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(p):
    try:
        return open(os.path.join(K, p), encoding='utf-8').read()
    except OSError:
        need(False, 'cannot read ' + p)
        return ''


def body(src, signature):
    at = src.find(signature)
    return src[at:src.find('\n}\n', at) + 3] if at >= 0 else ''


def ordered(text, *parts):
    at = 0
    for p in parts:
        at = text.find(p, at)
        if at < 0:
            return False
        at += len(p)
    return True


X = 'xbmc/cores/VideoPlayer/'
vp = read(X + 'VideoPlayer.cpp')
vh = read(X + 'VideoPlayer.h')

need('#include "ForcedSubtitleStandIn.h"' in vp, 'VideoPlayer.cpp includes ForcedSubtitleStandIn.h')
need(re.search(r'\n            ForcedSubtitleStandIn\.h\n', read(X + 'CMakeLists.txt')) is not None,
     'the header is in the build (CMakeLists.txt)')
need(re.search(r'struct\s*\{\s*int source = STREAM_SOURCE_NONE;\s*int64_t demuxerId = -1;\s*int id = -1;\s*\}\s*'
               r'm_subtitleStandInFor;', vh) is not None and
     'bool ReadForcedInAudioLanguage(const SelectionStream& chosen);' in vh and
     'void EndForcedStandIn();' in vh and 'void ForgetForcedStandIn();' in vh,
     'VideoPlayer.h: the stream stood in for, none at first, and the three functions')

# the start, default settings
ods = body(vp, 'void CVideoPlayer::OpenDefaultStreams(bool reset)')
need(ordered(ods, '  m_subtitleStandInFor = {};\n',
             'const int subtitleIndex = trackIndex(',
             'StreamType::SUBTITLE, m_processInfo->GetVideoSettings().m_SubtitleStream, subtitlePid);',
             'PredicateSubtitlePriority psp(as.language, subtitleIndex);'),
     'OpenDefaultStreams(): chosen anew, nothing stood in for, before the subtitles are chosen')
need(ordered(ods, 'if (isDefaultVideosettings)',
             'if (!psp.relevant(stream) && !(forcedOnly >= 0 && &stream == &subtitles.front()))\n          visible = false;',
             'const bool forcedRead{!visible && ReadForcedInAudioLanguage(stream)};',
             'if (!forcedRead && !visible && StreamUtils::IsCodecSupportForcedOverlay(stream.codecId) &&\n'
             '            !stream.language.Matches(as.language))\n        {\n          KeepHiddenChoice(stream);\n          valid = false;'),
     'OpenDefaultStreams(): hidden, the stand-in read before Kodi\'s rule, which closes only where none is read')

# shown, hidden
vis = vp[vp.find('pMsg->IsType(CDVDMsg::PLAYER_SET_SUBTITLESTREAM_VISIBLE)'):]
vis = vis[:vis.find('pMsg->IsType(CDVDMsg::PLAYER_SET_PROGRAM)')]
need(ordered(vis, 'bool isVisible = std::static_pointer_cast<CDVDMsgBool>(pMsg)->m_value;',
             '      if (isVisible)\n        EndForcedStandIn();',
             'const auto& ss = m_SelectionStreams.Get(StreamType::SUBTITLE, GetSubtitle());'),
     'shown: the stream chosen comes back before the stream to show is looked at')
need(ordered(vis, 'SetSubtitleVisibleInternal(isVisible);', 'const SelectionStream chosen{ss};',
             'const bool forcedRead{!isVisible && (m_subtitleStandInFor.source != STREAM_SOURCE_NONE ||\n'
             '                                           ReadForcedInAudioLanguage(chosen))};',
             'if (!forcedRead && !isVisible && StreamUtils::IsCodecSupportForcedOverlay(chosen.codecId) &&\n'
             '          !chosen.language.Matches(as.language))\n      {\n        KeepHiddenChoice(chosen);\n        CloseStream(m_CurrentSubtitle, false);'),
     'hidden: one standing in stays, else the stand-in read, before Kodi\'s rule, which closes only where none is')

# the user's choice
sel = vp[vp.find('pMsg->IsType(CDVDMsg::PLAYER_SET_SUBTITLESTREAM))'):]
sel = sel[:sel.find('pMsg->IsType(CDVDMsg::PLAYER_SET_SUBTITLESTREAM_VISIBLE)')]
need(ordered(sel, 'auto pMsg2 = std::static_pointer_cast<CDVDMsgPlayerSetSubtitleStream>(pMsg);',
             'ForgetForcedStandIn();', 'SelectionStream& st = m_SelectionStreams.Get(StreamType::SUBTITLE'),
     'a stream the user chooses: none stands in any more, before it is opened')

# the audio changed
afs = body(vp, 'void CVideoPlayer::AdaptForcedSubtitles()')
need(ordered(afs, 'if (ss.flags & StreamFlags::FLAG_FORCED)\n  {\n', 'ForgetForcedStandIn();',
             'SetSubtitleVisibleInternal(isVisible);\n  }',
             '  else if (!m_VideoPlayerVideo->IsSubtitleEnabled())\n    ReadForcedInAudioLanguage(ss);\n}'),
     'the audio changed: Kodi\'s forced streams first (the stand-in forgotten), else hidden, the stand-in read')
need(vp.count('AdaptForcedSubtitles();') == 1 and
     ordered(vp, 'OpenStream(m_CurrentAudio, st.demuxerId, st.id, st.source);\n          AdaptForcedSubtitles();'),
     'AdaptForcedSubtitles(): after the new audio stream is open, its only call')

# the stand-in
rf = body(vp, 'bool CVideoPlayer::ReadForcedInAudioLanguage(const SelectionStream& chosen)')
need(ordered(rf, 'if (!m_pInputStream || m_pInputStream->IsStreamType(DVDSTREAM_TYPE_DVD) || PlaysBlurayMenus())\n'
                 '    return false;', 'StandIn('),
     'the stand-in: neither on a DVD nor with a Blu-ray\'s menus, before anything is chosen')
need(ordered(rf, 'const SelectionStream as{m_SelectionStreams.Get(StreamType::AUDIO, GetAudioStream())};',
             'PredicateSubtitlePriority psp(as.language, m_processInfo->GetVideoSettings().m_SubtitleStream);',
             'm_SelectionStreams.Get(StreamType::SUBTITLE, psp)', 'KODI::VIDEOPLAYER::FORCEDSUBTITLES::StandIn(',
             'streams, chosenAt,',
             'return StreamUtils::IsCodecSupportForcedOverlay(s.codecId) &&\n'
             '               STREAM_SOURCE_MASK(s.source) != STREAM_SOURCE_NAV;',
             '[&as](const SelectionStream& s) { return s.language.Matches(as.language); });',
             'if (at < 0)\n    return false;'),
     'the stand-in: the audio played, the player\'s order, the predicates of the test, none: Kodi\'s rule')
need(re.search(r'if \(streams\[i\]\.source == chosen\.source && streams\[i\]\.demuxerId == chosen\.demuxerId &&\s*'
               r'streams\[i\]\.id == chosen\.id\)\s*chosenAt = static_cast<int>\(i\);', rf) is not None,
     'the stand-in: the stream chosen found by its source, demuxer and id')
need(ordered(rf, 'if (at == chosenAt || chosen.source == STREAM_SOURCE_NONE)\n    m_subtitleStandInFor = {};',
             'm_subtitleStandInFor = {chosen.source, chosen.demuxerId, chosen.id};'),
     'the stand-in: the stream chosen kept only where another is read in its place')
need(ordered(rf, 'if (!read.IsCurrent(m_CurrentSubtitle))\n  {',
             'TellDiscStreamChoice(StreamType::SUBTITLE, read.demuxerId, read.id, read.source, false);',
             'ReopenSubtitleStream(read);', 'SetEnableStream(m_CurrentSubtitle, false);', '  else\n    UpdateContentState();',
             'return true;'),
     'the stand-in: the disc told (hidden), opened, left hidden in the demuxer; the report updated otherwise')

ef = body(vp, 'void CVideoPlayer::EndForcedStandIn()')
need(ordered(ef, 'if (m_subtitleStandInFor.source == STREAM_SOURCE_NONE)\n    return;',
             'm_SelectionStreams.TypeIndexOf(StreamType::SUBTITLE, m_subtitleStandInFor.source,',
             'm_subtitleStandInFor = {};', 'if (index < 0)', 'UpdateContentState();',
             'if (!chosen.IsCurrent(m_CurrentSubtitle))',
             'TellDiscStreamChoice(StreamType::SUBTITLE, chosen.demuxerId, chosen.id, chosen.source,\n'
             '                         !m_subtitlesForNow);',
             'ReopenSubtitleStream(chosen);', 'else\n    UpdateContentState();'),
     'shown again: the stream chosen opened again and the disc told (shown), the stand-in forgotten first')
fg = body(vp, 'void CVideoPlayer::ForgetForcedStandIn()')
need(ordered(fg, 'if (m_subtitleStandInFor.source == STREAM_SOURCE_NONE)\n    return;', 'm_subtitleStandInFor = {};',
             'UpdateContentState();'), 'forgotten: the report updated')

ucs = body(vp, 'void CVideoPlayer::UpdateContentState()')
need(ordered(ucs, 'm_content.m_subtitleIndex =\n      m_SelectionStreams.TypeIndexOf(StreamType::SUBTITLE, m_CurrentSubtitle.source,',
             'if (m_subtitleStandInFor.source != STREAM_SOURCE_NONE)',
             'StreamType::SUBTITLE, m_subtitleStandInFor.source, m_subtitleStandInFor.demuxerId,',
             'if (chosen >= 0)\n      m_content.m_subtitleIndex = chosen;', 'IsStreamType(DVDSTREAM_TYPE_DVD)'),
     'the player reports the stream chosen while another stands in (before the DVD\'s own)')
code = re.sub(r'//[^\n]*', '', vp)
need(code.count('ReadForcedInAudioLanguage(') == 4 and code.count('EndForcedStandIn()') == 2 and
     code.count('ForgetForcedStandIn()') == 4 and
     ordered(body(vp, 'bool CVideoPlayer::ShowForcedOnly()'), 'ForgetForcedStandIn();', 'OpenStream(m_CurrentSubtitle,'),
     'the stand-in read at the start, on hiding and on an audio change only; ended and forgotten where above only')

# A forced object is evidence about the decoded stream, including a hidden
# stand-in. The observable note must remain separate from its track flags.
sub = read(X + 'VideoPlayerSubtitle.cpp')
packet = body(sub, 'bool CVideoPlayerSubtitle::ProcessPacket(')
need(ordered(packet, 'std::unique_lock lock(m_section);', 'if (m_pOverlayCodec)',
             'return DecodePacket(pPacket);', 'AV_CODEC_ID_DVD_SUBTITLE', 'return false;'),
     'only an object from the overlay decoder can supply the PGS observation')
data = body(vp, 'void CVideoPlayer::ProcessSubData(')
need(ordered(data, 'CDVDMsgDemuxerPacket packet(pPacket, drop);',
             'm_VideoPlayerSubtitle->ProcessPacket(packet) &&',
             'm_SelectionStreams.MarkForcedPgs(m_CurrentSubtitle)', 'std::unique_lock lock(m_content.m_section);',
             'm_content.m_selectionStreams.MarkForcedPgs(m_CurrentSubtitle);', 'SignalSubtitleInfoChange();'),
     'report the decoded stream, once, and update the copy under its lock')
info = body(vp, 'void CVideoPlayer::GetSubtitleStreamInfo(')
need(ordered(info, 'std::unique_lock lock(m_content.m_section);', 'm_content.m_selectionStreams.Get(',
             'info.name = s.name;', 'info.flags = s.flags;', 'info.hasForcedPgs = s.hasForcedPgs;') and
     info.count('info.flags') == 1, 'keep the stream flags and the PGS observation separate')
need('bool hasForcedPgs{false};' in read(X + 'Interface/StreamInfo.h') and
     'bool hasForcedPgs{false};' in vh, 'the observation starts clear in both the stream and the list entry')

print('FORCEDSTANDIN-SRC %s' % ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
