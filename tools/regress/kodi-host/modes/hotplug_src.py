#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""hotplug_src.py <kodi tree>: in the source, what the host test of the outputs read again after a hot-plug event
(audio-kept: KEEP_OUTPUTS::OutputsChangedSince(), DecideSoundAgain()) cannot run (issue #43):

- CWinSystemGbm::RefreshModes(), which runs once for the hot-plug events of the device in use, reads the other
  outputs again (CDRMUtils::RefreshOtherOutputs()) before it looks at Kodi's own output, also where Kodi shows itself
  on no output, and has the outputs looked at again (CDRMDisplayWatch::LookAgain()) where one changed;
- RefreshOtherOutputs() probes each output other than Kodi's own (CDRMConnector::Refresh(): drmModeGetConnector() by
  the master), compares the reads with OutputsChangedSince(), and marks the decision of the sound to be made again;
- CDRMUtils::SoundOutputsChanged() takes that mark (DecideSoundAgain()), and DecideSoundOutputs() clears it;
- the look of CDRMDisplayWatch is owed again where LookAgain() was called;
- (issue #61) CDRMUtils::FindCrtc() takes the mode that the console left only where the display lists it
  (MODELIST::StartsInConsoleMode(), with the comparison of MakeResolutions(), MODELIST::SameResolution());
- (issue #61) the side by side drawn for a display that shows two pictures by itself does not hold the look at the
  modes back (CWinSystemGbm::ModesInTheWay()).
Prints HOTPLUG-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import re
import sys

K = sys.argv[1]
G = os.path.join(K, 'xbmc/windowing/gbm')
fails = []


def read(rel):
    return open(os.path.join(G, rel), encoding='utf-8').read()


def body(text, signature):
    i = text.find(signature)
    if i < 0:
        return ''
    j = text.find('\n{\n', i)
    k = text.find('\n}\n', j)
    return text[j:k] if j >= 0 and k >= 0 else ''


def need(cond, what):
    if not cond:
        fails.append(what)


wsg = read('WinSystemGbm.cpp')
refresh = body(wsg, 'void CWinSystemGbm::RefreshModes()')
need(refresh, 'CWinSystemGbm::RefreshModes() not found')
counted = refresh.find('m_modesHotplugs = hotplugs;')
other = refresh.find('drm->RefreshOtherOutputs()')
own = refresh.find('drmModeGetConnector(')
need(counted >= 0 and other > counted, 'RefreshModes() does not read the other outputs again once per event')
need(own < 0 or other < own, "RefreshModes() reads the other outputs after Kodi's own output, not before")
before = refresh[:other] if other >= 0 else refresh
need(not re.search(r'if \(!m_displayWatch \|\| !connector\)', before),
     'RefreshModes() reads nothing again where Kodi shows itself on no output')
need(re.search(r'if \(drm->RefreshOtherOutputs\(\)\)\s*m_displayWatch->LookAgain\(\);', refresh),
     'RefreshModes() does not have the outputs looked at again where one changed')

utils = read('drm/DRMUtils.cpp')
roo = body(utils, 'bool CDRMUtils::RefreshOtherOutputs()')
need(roo, 'CDRMUtils::RefreshOtherOutputs() not found')
need(re.search(r'if \(connector\.get\(\) == m_connector\)\s*continue;', roo),
     "RefreshOtherOutputs() does not leave Kodi's own output to RefreshModes()")
need('connector->Refresh();' in roo, 'RefreshOtherOutputs() does not probe the outputs (CDRMConnector::Refresh())')
need('KEEP_OUTPUTS::OutputsChangedSince(before, now)' in roo, 'RefreshOtherOutputs() does not compare the reads')
need(re.search(r'if \(!changed\.empty\(\)\)\s*m_ownOutputsChanged = true;', roo),
     'RefreshOtherOutputs() does not mark the decision of the sound to be made again')
soc = body(utils, 'bool CDRMUtils::SoundOutputsChanged() const')
need('KEEP_OUTPUTS::DecideSoundAgain(' in soc and 'm_ownOutputsChanged' in soc,
     'SoundOutputsChanged() does not take an output that changed')
dso = body(utils, 'void CDRMUtils::DecideSoundOutputs(')
need('m_ownOutputsChanged = false;' in dso, 'DecideSoundOutputs() does not clear the mark')
conn = read('drm/DRMConnector.cpp')
need(re.search(r'bool CDRMConnector::Refresh\(\)\n\{[^}]*drmModeGetConnector\(m_fd,', conn),
     'CDRMConnector::Refresh() is not a probe (drmModeGetConnector())')

watch = read('drm/DRMDisplayWatch.cpp')
need(re.search(r'if \(m_lookAgain\.exchange\(false[^)]*\)\)\s*pending = true;', watch),
     'CDRMDisplayWatch does not look at the outputs again after LookAgain()')
header = read('drm/DRMDisplayWatch.h')
need(re.search(r'void LookAgain\(\) \{ m_lookAgain\.store\(true', header), 'CDRMDisplayWatch::LookAgain() not found')

# (issue #61) a start in a mode that the display lists
crtc = body(utils, 'bool CDRMUtils::FindCrtc()')
listed = crtc.find('!ConsoleModeListed(*m_orig_crtc->GetMode())')
taken = crtc.find('m_mode = m_orig_crtc->GetMode();')
need(listed >= 0 and taken > listed, 'FindCrtc() takes the mode the console left without asking whether the display lists it')
cml = body(utils, 'bool CDRMUtils::ConsoleModeListed(')
need('MODELIST::StartsInConsoleMode(console, modes,' in cml and 'GetResolutionInfo(&mode)' in cml,
     'ConsoleModeListed() does not ask MODELIST::StartsInConsoleMode() with the resolutions of the modes')
mres = body(wsg, 'void CWinSystemGbm::MakeResolutions(')
need('MODELIST::SameResolution(current, res)' in mres,
     'MakeResolutions() does not find the desktop resolution by MODELIST::SameResolution()')

# (issue #61) the 2D modes of AR glasses taken while they are in 3D
way = body(wsg, 'const char* CWinSystemGbm::ModesInTheWay()')
need('busy.twoPictures = ShowsTwoPictures();' in way,
     'ModesInTheWay() does not say when the display shows two pictures by itself')

for f in fails:
    print('FAIL: ' + f)
print('HOTPLUG-SRC PASSED' if not fails else 'HOTPLUG-SRC FAILED: %d' % len(fails))
sys.exit(1 if fails else 0)
