#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""othersoff_src.py <kodi tree>: in the source, that on nvidia-drm the outputs that Kodi does not use go off in a commit
of their own (CDRMAtomic::CommitOtherOutputsOff(), Hades 3.0). In the commit of a frame, nvidia-modeset set the output of
Kodi up again with them, and the display went black a second time, ten seconds after the start.

- DrmAtomicCommit() asks for them with the frame only on the other drivers;
- the commit of their own is made of a request of its own: the request of the frame and what is known of its properties
  are put back before anything else happens, whether anything changes or not;
- it names nothing of Kodi's output, waits for the change (no NONBLOCK, no page flip event), and one that is refused is
  told and tried again as before (OtherOutputsOffRefused()).
Prints OTHERSOFF-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import re
import sys

text = open(os.path.join(sys.argv[1], 'xbmc/windowing/gbm/drm/DRMAtomic.cpp'), encoding='utf-8').read()
fails = []


def body(signature):
    i = text.find('CDRMAtomic::' + signature)
    j = text.find('\n{\n', i)
    k = text.find('\n}\n', j)
    if min(i, j, k) < 0:
        fails.append(signature + ' not found')
        return ''
    return re.sub(r'//[^\n]*', '', text[j:k])


def need(cond, what):
    if not cond:
        fails.append(what)


commit = re.sub(r'\s+', ' ', body('DrmAtomicCommit('))
need('if (DriverName() == "nvidia-drm") CommitOtherOutputsOff(); else if (DisableOtherOutputs(flags)) '
     '{ tells = false; othersOff = true; }' in commit and commit.count('DisableOtherOutputs(flags))') == 1,
     'the outputs that Kodi does not use are asked for with the frame on nvidia-drm')
own = body('CommitOtherOutputsOff()')
order = [own.find(s) for s in ('CDRMAtomicRequest off;', 'std::exchange(m_req, &off);',
                               'const bool frameFailure = m_propertyFailure;', 'changes = DisableOtherOutputs(flags);',
                               'm_propertyFailure = frameFailure;', 'm_req = frame;', 'if (!changes)',
                               'drmModeAtomicCommit(m_fd, off.Get(), flags, nullptr)', 'OtherOutputsOffRefused(error);',
                               'off.CacheProperties();')]
need(all(i >= 0 for i in order) and order == sorted(order),
     'the request of the frame is not put back before the commit of the other outputs, or a refused one is not told')
need(not re.search(r'NONBLOCK|PAGE_FLIP|m_crtc|m_gui_plane|m_video_plane|FB_ID', own),
     'the commit of the other outputs names something of the output of Kodi, or does not wait')

for f in fails:
    print('FAIL: ' + f)
if not fails:
    print('OTHERSOFF-SRC PASSED')
sys.exit(1 if fails else 0)
