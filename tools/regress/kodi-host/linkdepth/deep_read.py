#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Use the actual transition and read path, with no DRM, I2C or display."""
from pathlib import Path
import sys

src = Path(sys.argv[1]) / 'xbmc/windowing/gbm'
gbm = (src/'WinSystemGbm.cpp').read_text()
hdr = (src/'WinSystemGbm.h').read_text()
gles = (src/'WinSystemGbmGLESContext.cpp').read_text()

def between(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]

queue = between(gbm, 'void CWinSystemGbm::QueueLinkDepth(', '\n}\n')
parts = {
    'resend': between(gbm[gbm.index('void CWinSystemGbm::RequeueOutputProperties()'):],
                      'if (m_deepLockArmed', 'drm->AllowModeset();'),
    'key': between(gbm, 'std::string CWinSystemGbm::OutputModeKey() const', '\n}\n').replace('CWinSystemGbm::','') + '\n}',
    'fields': between(hdr, 'std::set<std::string> m_deepCapped;', 'void ReadLinkDepthOutput('),
    'cap': between(queue, 'const bool deepCapped =', 'LinkDepthOutput linkDepth'),
    'arm': queue[queue.index('if (setsHead || step.raises)'):],
    'look': between(gles, 'void CWinSystemGbmGLESContext::LookForDeepLock()', '\n}\n').replace('CWinSystemGbmGLESContext::','').replace('std::this_thread::sleep_for(', 'Slept(') + '\n}',
}
code = Path(__file__).with_name('deep_read.cpp.in').read_text()
for name, value in parts.items():
    marker = '//@@' + name
    assert code.count(marker) == 1 and value.strip(), name
    code = code.replace(marker, value)
assert '//@@' not in code
print(code)
