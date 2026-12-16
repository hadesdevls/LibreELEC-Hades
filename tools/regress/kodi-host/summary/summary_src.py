#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# summary_src.py <Kodi tree>: the playback summary (xbmc/utils/PlaybackSummary.h) in the source, what
# summary_test.cpp cannot run: it is looked at with what is published of Dolby Vision, after the throttle of that
# pass (twice a second at most), never from the pass of every frame; its facts are read from memory (nothing asked
# of the kernel, the card or a file), and among them what settles by itself after the video began (what became of VRR,
# HDR10 adapted, the 3D signal, the size, the sound as its decoder says it); its values are worked out by the code of
# the player information, once, the
# page closed or not, and its keys alone are published then; they are emptied when the video ends or another
# begins, before the state and the video that say whose they are, which are published after the values; the keys
# stay when only the page closes; what a skin read of the video stream (hades.src.hdrtype) is said only while a
# video plays; the lost frames and the speakers named by nothing keep to the page's passes; each key is one of the
# page's; and the pass is timed in kodi.log.
# Prints FAIL lines and SUMMARY-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


C = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
H = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.h')
S = read('xbmc/utils/PlaybackSummary.h')
dvinfo = body(C, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
summ = body(C, 'void CWinSystemGbmGLESContext::PublishPlaybackSummary(')
pinfo = body(C, 'void CWinSystemGbmGLESContext::PublishPlayerInfo(bool summary)')
present = body(C, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)')

# ---- where it is looked at
calls = [l for l in C.split('\n') if 'PublishPlaybackSummary(' in l and not l.strip().startswith('//')]
throttle = dvinfo.find('m_dvPublishTime = now;')
call = dvinfo.find('PublishPlaybackSummary(info, now);')
need(len(calls) == 2 and summ and throttle > 0 and call > throttle and
     0 <= dvinfo.find('if (!force && now - m_dvPublishTime < std::chrono::milliseconds(500))') < throttle,
     'the summary is looked at in PublishDVInfo() alone, after its throttle of 500 ms (its definition and one call)')
need('PublishPlaybackSummary' not in present and 'm_playSummary' not in present,
     'nothing of the summary in the pass of every frame (PresentRender())')
need(re.search(r'if \(!summary && !publishing\.values && !m_playerInfoShown\)\n\s+return;', pinfo) is not None and
     re.search(r'if \(!summary && publishing\.values && m_playerInfoShown &&\n\s+now - m_playerInfoTime < '
               r'std::chrono::milliseconds\(500\)\)\n\s+return;', pinfo) is not None,
     'the player information still returns at once with the page closed and nothing due (its call at every frame)')

# ---- its facts: from memory
for bad in ('drmModeGetPropertyBlob', 'ReadPropertyValue', 'drmGetVersion', 'ifstream', 'fopen', 'ioctl',
            'ReadOutputEotf', 'GetConnector', 'Edid', 'SoundOutputs'):
    need(bad not in summ, 'the facts of the summary are not read with ' + bad)
need('ae->GetCurrentSinkFormat(format)' in summ and 'player->GetAudioStream()' in summ and
     'm_DRM->GetSelectedMode()' in summ and 'DVBRIDGE::VideoNumber()' in summ and
     'value("hades.dv.layers")' in summ and 'value("hades.out.hdrtype")' in summ,
     'the facts: the sink, the stream of sound, the mode as set, the video, the badge with its layers, the output')
need('VideoBadge(' in summ, 'the layers count as the badge names them (a FEL missing for a moment is no change)')
need('VrrVideoApplied()' in summ and 'VrrVideoMeasuredHz() > 0.0' in summ and 'm_hdr10Adapt.Read()' in summ and
     'm_hdr10AdaptShownNs.load(' in summ and 'HDR10PlusInVideo() ? "hdr10plus"' in summ and
     'm_stereo3dSignal.load(' in summ and 'cache.GetVideoWidth()' in summ,
     'what settles by itself after the video began is among the facts: what became of VRR and its measured rate, '
     'HDR10 adapted and whether it was drawn in the last second, HDR10+, the 3D signal, the size of the video')
need('audio.codecName' in summ and 'cache.GetAudioChannels()' in summ and 'presentation.bedName' in summ,
     'the sound as its decoder says it is among the facts: its codec, its channels and the bed of its objects')

# ---- the order: emptied, the values, then the video and the state
clear = summ.find('if (step.clear)')
values = summ.find('if (step.publish)\n    PublishPlayerInfo(true);')
idp = summ.find('home->SetProperty(SUM::ID_PROPERTY, id);')
state = summ.find('home->SetProperty(SUM::STATE_PROPERTY, state);')
need(0 < clear < values < idp < state, 'emptied first, then the values, then the video and the state')
need(len(re.findall(r'PublishPlayerInfo\(true\)', C)) == 1,
     'the values of the summary are worked out from one place, when it is due')
need(re.search(r'for \(const std::string_view key : SUM::KEYS\)\n\s+\{\n\s+auto& published = '
               r'm_playerInfoPublished\[std::string\(key\)\];\n\s+if \(!published\.empty\(\)\)\n\s+\{\n\s+'
               r'home->SetProperty\(std::string\(key\), ""\);\n\s+published\.clear\(\);', summ) is not None,
     'emptied: each key of the summary, with what the page holds as published')

# ---- the pass of the player information for the summary
need('const bool shown = publishing.values || summary;' in pinfo,
     'a pass for the summary works the values out, the page closed or not')
need(re.search(r'if \(!publishing\.values\)\n\s+\{\n\s+const bool ofSummary = '
               r'KODI::UTILS::PLAYBACK_SUMMARY::IsKey\(key\);\n\s+if \(summary \? !ofSummary : '
               r'\(ofSummary && summaryKept\)\)\n\s+continue;', pinfo) is not None and
     'm_playSummary.GetState() != KODI::UTILS::PLAYBACK_SUMMARY::State::NONE' in pinfo,
     'the page closed: a pass for the summary publishes its keys alone; closing the page keeps them while a video '
     'has a summary')
need(re.search(r'if \(publishing\.values \|\| !summary\)\n\s+\{\n\s+m_playerInfoShown = publishing\.values;', pinfo)
     is not None, 'a pass for the summary alone is not taken for the page (its next frame returns at once)')
need('if (publishing.values && Speakers(channels, bed).empty()' in pinfo,
     'kodi.log on the speakers named by nothing counts 3 s of the page open, not passes of the summary')
need(re.search(r'counted apart\. Hades: with the\n\s+// passes of the page \(or the check\), not those of the '
               r'playback summary alone\n\s+if \(publishing\.values\)\n\s+\{\n\s+const double t', pinfo) is not None,
     'the lost frames are sampled with the page\'s passes alone')
need('"Playback summary: its values published in {:.1f} ms' in pinfo and 'if (summary && !publishing.values)' in pinfo,
     'kodi.log times a pass for the summary (INFO the first time and from 12 ms)')

# ---- what the video stream is: while a video plays
need(re.search(r'if \(const auto videoPlayer = CServiceBroker::GetAppComponents\(\)\.GetComponent<CApplicationPlayer>'
               r'\(\);\n\s+videoPlayer && videoPlayer->IsPlayingVideo\(\)\)\n\s+\{\n\s+const int decodedTransfer',
               dvinfo) is not None and '{"hades.src.hdrtype", ""},' in dvinfo,
     'hades.src.hdrtype and hades.src.dv: empty with no video (not the last one\'s)')

# ---- the keys: each one of the page's
keys = re.findall(r'^\s+"(hades\.[a-z0-9.]+)",$', S[S.find('KEYS{'):S.find('};', S.find('KEYS{'))], re.M)
page = set(re.findall(r'\{"(hades\.[a-z0-9.]+)", ""\}', pinfo)) | \
    set(re.findall(r'info\["(hades\.[a-z0-9.]+)"\] = "";', pinfo))
need(len(keys) == 23 and all(k in page for k in keys),
     f'the {len(keys)} keys of the summary are the page\'s own (not in it: {[k for k in keys if k not in page]})')
need('#include "utils/PlaybackSummary.h"' in H and 'PlaybackSummary.h' in read('xbmc/utils/CMakeLists.txt'),
     'the header is included and listed')
need('LOGINFO' in summ and '"Playback summary of video {}: {}; the display is sent {} ({} bits); the sound "' in summ,
     'kodi.log says the summary of each video when it is ready')

print('SUMMARY-SRC', 'PASSED' if not fails else f'FAILED ({len(fails)})')
sys.exit(1 if fails else 0)
