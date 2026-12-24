#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""relink_src.py <kodi tree>: in the source, what the host test of a display that lost the link (relink_test.cpp)
cannot run: what the window system does for one while native Dolby Vision is on (HotplugRelink.h):

- the display is read twice there (ReadScdcTwiceOf()), and the decision has what both reads said and whether native
  output was on when they began;
- Verdict::RELINK_NATIVE leaves native output as at the end of a video (EndDVBridge()) and keeps what came of it
  (DVRelinkTried()): it does not turn the output off and on under the transport (Hide());
- a restoration that the driver refused is asked for again also while the renderer draws natively (PresentRender());
- no frame of native output begins it again before its time (RenderDVBridge()), and none of those counts as one that
  could not be shown (DVBridgeFrameShown()), which would end native output for the whole video;
- native output that begins, or ends for another reason, ends the wait.
Prints RELINK-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import re
import sys

text = open(os.path.join(sys.argv[1], 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp'), encoding='utf-8').read()
C = 'CWinSystemGbmGLESContext::'
fails = []


def body(signature):
    i = text.find(C + signature)
    j = text.find('\n{\n', i)
    k = text.find('\n}\n', j)
    if min(i, j, k) < 0:
        fails.append(signature + ' not found')
        return ''
    return re.sub(r'//[^\n]*', '', text[j:k])


def need(cond, what):
    if not cond:
        fails.append(what)


need(re.search(r'facts\.nativeDV \? ReadScdcTwiceOf : ReadScdcOf', body('RelinkWithOutputs(')),
     'the display is not read twice while native Dolby Vision is on')
look = body('LookForRelink()')
need('facts.lossConfirmed = read.confirmed;' in look and 'facts.readInNative = m_relinkFacts.nativeDV;' in look,
     'the decision does not have what the two reads said')
# (3.0) the display in use read first, the outputs probed only where that does not end the look: never first on nvidia-drm
first = look.find('switch (HOTPLUG_RELINK::FirstLook(facts, canRead))')
need(look.count('RelinkProbe(') == 3 and 'OutputsOfDevice(fd, true)' not in look and
     0 <= look.find('if (first && !HOTPLUG_RELINK::ReadIsEnough(read.sink))') < look.find('RelinkProbe(m_relinkFacts, false);') and
     0 <= look.find('HOTPLUG_RELINK::OutputsRefreshed(true,') < look.find('RelinkProbe({}, true);') < first <
     look.rfind('RelinkProbe(facts, false);'), 'the outputs are probed before the display in use is read')
case = look[look.find('case HOTPLUG_RELINK::First::NOTHING:', first):look.find('case HOTPLUG_RELINK::First::READ:', first)]
need('RelinkDecide(' in case and case.rstrip().endswith('return;') and 'RelinkProbe(' not in case,
     'a look that can change nothing probes the outputs')
need(look.count('m_relinkNotProbed = true;') == 2 and look.count('m_relinkNotProbed = false;') == 1 and
     'if (std::exchange(m_relinkProbeOnly, false))' in look and 'm_relinkProbeOnly = only;' in body('RelinkProbe('),
     'the outputs are not known again for the next event')
decide = body('RelinkDecide(')
native = decide.find('Verdict::RELINK_NATIVE')
end = decide.find('return;', native)
branch = decide[native:end] if 0 <= native < end else ''
need('DVRelinkTried(EndDVBridge());' in branch and 'Hide()' not in branch and end < decide.find('Verdict::RELINK)'),
     'native output is not left as at the end of a video for the display')
present = body('PresentRender(')
need(re.search(r'if \(!m_dvRendererNative \|\| m_dvNativeRelink\.Leaves\(\)\)', present),
     'a refused restoration is not asked for again while the renderer draws natively')
render = body('RenderDVBridge(')
need(re.search(r'if \(m_dvNativeRelink\.Holds\([^;]*\|\| !BeginDVBridge\(\)\)', render),
     'native output begins again before its time')
shown = body('DVBridgeFrameShown(')
holds, counts = shown.find('if (!shown && m_dvNativeRelink.Holds('), shown.find('m_dvFailedFrames++')
need(0 <= holds < counts, 'a frame not drawn because of the link counts as one that could not be shown')
need('m_dvNativeRelink.Ended();' in body('DVNativeOutputBegins()') and
     'm_dvNativeRelink.Ended();' in body('DVNativeOutputEnds('), 'the wait outlives native output')

for f in fails:
    print('FAIL: ' + f)
if not fails:
    print('RELINK-SRC PASSED')
sys.exit(1 if fails else 0)
