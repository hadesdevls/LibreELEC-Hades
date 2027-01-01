# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# panel_facts_src.py <Kodi tree>: in the source, what sound_changes_test.cpp and light_seen_test.cpp cannot run: the
# window system tells SoundChanges.h every setting and every fact of the sound that it asks for, and publishes its line;
# it gives the light of each picture of Dolby Vision to the graph of the film in the order that it takes, both where the
# picture goes out as Dolby Vision (min, avg, max) and where it is converted (min, max, avg), once for a picture shown
# again; and the graph is drawn only while the player information is open. Prints FAIL lines and PANEL-FACTS-SRC PASSED
# or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        depth += {'{': 1, '}': -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    return ''


def bare(text):
    return re.sub(r'\s+', ' ', re.sub(r'//[^\n]*', '', text))


cpp = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')

# the sound
struct = re.sub(r'//[^\n]*', '', body(read('xbmc/settings/SoundChanges.h'), 'struct Now'))
members = re.findall(r'\b(?:bool|int|float|double) (\w+) =', struct)
need(len(members) >= 20, 'SoundChanges.h: the members of Now are not read (%d)' % len(members))
line = body(cpp, 'std::string SoundChangedLine(')
for name in members:
    need(re.search(r'\bnow\.%s\s*(?:\+|\|)?=[^=]' % name, line), 'SoundChangedLine() does not say %s' % name)
need(re.search(r'if \(!sound\.ready \|\| !settings\)\s*return \{\};', line), 'a line without sound that plays')
need('info["hades.audio.changed"] = SoundChangedLine(sound, *player);' in cpp, 'hades.audio.changed is not published')
plan = bare(body(cpp, 'void CWinSystemGbmGLESContext::SpeakerPlanInfo('))
ears, fold = plan.find('if (info["hades.audio.format"] == "binaural") return;'), plan.find('swr_build_matrix2(')
need(0 < plan.find('info["hades.audio.sent"]') < ears < fold, 'on headphones, channels are said to be folded or left out')
need(0 < cpp.find('info["hades.audio.format"] = "binaural";') < cpp.find('    SpeakerPlanInfo(info, '),
     'the row of the channels is made before it is known that headphones play')

# the light
converted, shown = bare(cpp), bare(body(cpp, 'void CWinSystemGbmGLESContext::DVBridgeFrameShown('))
need('m_lightSeen.Picture(l1[2], l1[1]);' in shown and 'GetPresentedDetail().l1;' in shown,
     'the light of a picture sent as Dolby Vision: its codes are (min, avg, max)')
need(re.search(r'm_convertLight = \{static_cast<int>\(light\.l1\[0\]\), static_cast<int>\(light\.l1\[1\]\), '
               r'static_cast<int>\(light\.l1\[2\]\)\}; m_lightSeen\.Picture\(m_convertLight\[1\], m_convertLight\[2\]\);',
               converted), 'the light of a converted picture: its codes are (min, max, avg)')
need('if (reconstructed && (serial == 0 || serial != m_convertLightSerial))' in converted,
     'a converted picture shown again is counted again')
need('PQToNits(l1[0]), PQToNits(l1[2]), PQToNits(l1[1])' in converted and
     '"{} / {} / {}", l1[0], l1[2], l1[1]' in converted, 'the row of a converted picture is min / avg / max')
watch = bare(body(cpp, 'void CWinSystemGbmGLESContext::WatchPlayback('))
need(re.search(r'if \(!m_playerInfoPage\) m_lightDrawn = \{\}; else if \(now - m_lightDrawn >= '
               r'std::chrono::seconds\(5\) && m_lightSeen\.TakeNew\(\)\)', watch),
     'the graph is drawn with the player information closed, or at each look')
need(re.search(r'steady = facts\.video != 0 && !player->IsPaused\(\) && player->GetPlaySpeed\(\) == 1\.0f && '
               r'!CServiceBroker::GetDataCacheCore\(\)\.IsSeeking\(\)', watch), 'what counts as playing is another thing')

# the codes, where dvbridge says their order
need(re.search(r'unsigned l1\[3\];\s*/\* the level 1 block: min, max, avg', read('tools/dvbridge/dvbridge_core.h')),
     'dvbridge_level1: its codes are no longer said to be min, max, avg')
need(re.search(r'int l1\[3\] = [^;]*; //!< L1 min, avg, max', read('xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.h')),
     'the detail of a picture sent as Dolby Vision: its codes are no longer said to be min, avg, max')

print('%d members of Now' % len(members))
print('PANEL-FACTS-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
