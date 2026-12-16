#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# edidreturn_src.py <Kodi tree>: the wait for the EDID of a display with Dolby Vision that is away as a video starts
# (EdidReturn.h) in the source, what edidreturn_test.cpp cannot run: DVNewVideo() waits after its look at the display
# and before what it tells the caller; AwaitEdidBack() resets the one wait per absence where an EDID was read, asks
# EDID_RETURN::Waits() with what was known of the display, looks at what the kernel has without a probe every POLL_MS,
# lets EDID_RETURN::Next() decide, ends where Kodi stops, marks the wait spent where it ran out, and looks at the
# display as any video does (CheckDisplayChange(), under its lock) where the EDID came back; the header is listed.
# (2.0) The EDID known is read under the lock of the looks, which AdoptOutput() takes for what it sets of the display;
# every look that reads an EDID, and a move to another output, let the next absence be waited for; and a look that
# reads nothing of the output (no connector from the kernel) leaves its hot-plug event unseen and blocks native output
# as an EDID that cannot be read does. Prints FAIL lines and EDIDRETURN-SRC PASSED or FAILED (n) last.
import os
import sys

K = sys.argv[1]
fails = []
G = 'xbmc/windowing/gbm/'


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
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 1] if b > 0 else ''


def before(text, first, second):
    a = text.find(first)
    b = text.find(second)
    return a >= 0 and b >= 0 and a < b


g = read(G + 'WinSystemGbm.cpp')
h = read(G + 'WinSystemGbm.h')
need('#include "EdidReturn.h"' in g, 'the window system includes EdidReturn.h')
need('EdidReturn.h' in read(G + 'CMakeLists.txt'), 'EdidReturn.h is listed in CMakeLists.txt')
need('  bool AwaitEdidBack(bool& another);\n' in h and '  std::atomic<bool> m_edidWaitSpent{false};\n' in h,
     'AwaitEdidBack() and the wait spent are declared')

nv = body(g, 'bool CWinSystemGbm::DVNewVideo()')
need(before(nv, '    changed = CheckDisplayChange(another);\n  }\n', '  if (AwaitEdidBack(anotherAfterWait))\n') and
     before(nv, '  if (AwaitEdidBack(anotherAfterWait))\n    changed = true;\n  another = another || anotherAfterWait;\n',
            '  if (!changed)\n    return another;\n'),
     'a video waits after its look at the display, and the caller is told what came back')

aw = body(g, 'bool CWinSystemGbm::AwaitEdidBack(bool& another)')
need('  const bool away = m_dvEdidUnread || m_displayGone;\n' in aw, 'away: no EDID that can be read, or nothing connected')
need(before(aw, '  if (!away)\n  {\n    m_edidWaitSpent = false;\n    return false;\n  }\n', 'EDID_RETURN::Waits('),
     'an EDID read lets the next absence be waited for')
need('EDID_RETURN::Waits(info && info->SupportsDolbyVision(), !known.empty(), away,\n' in aw and
     'm_displayAsleep, m_edidWaitSpent))\n    return false;\n' in aw,
     'only for a display known to take Dolby Vision, with its EDID, not asleep, once per absence')
need('drmModeGetConnectorCurrent(' in aw and 'drmModeGetConnector(' not in aw,
     'what the kernel has is read without a probe (nothing is asked of the display)')
need('    std::this_thread::sleep_for(std::chrono::milliseconds(EDID_RETURN::POLL_MS));\n' in aw,
     'a look every POLL_MS')
need('      connected = now->connection != DRM_MODE_DISCONNECTED;\n' in aw,
     'connected as CheckDisplayChange() counts it (anything but disconnected)')
need('                                       ? EDID_RETURN::Step::OUT\n'
     '                                       : EDID_RETURN::Next(waited, connected, edid, known);\n' in aw and
     'g_application.IsStopping()' in aw, 'EDID_RETURN::Next() decides, against the EDID known; Kodi stopping ends it')
need(before(aw, '    if (step == EDID_RETURN::Step::OUT)\n    {\n      m_edidWaitSpent = true;\n', 'return false;\n    }\n'),
     'a wait that runs out is spent')
need(aw.rstrip().endswith('    std::unique_lock lookLock(m_displayLookLock);\n    return CheckDisplayChange(another);\n  }'),
     'what came back is looked at as any video looks at it, under the lock of the looks')

# (2.0) the EDID known, read once under the lock of the looks (they write it, AdoptOutput() too), before the wait
need(before(aw, '  {\n    std::unique_lock lookLock(m_displayLookLock);\n    known = m_displayEdid;\n  }\n',
            'EDID_RETURN::Waits(') and aw.count('m_displayEdid') == 1,
     'the EDID known is read under the lock of the looks, once, before the wait')
ao = body(g, 'void CWinSystemGbm::AdoptOutput()')
at = ao.find('    std::unique_lock lookLock(m_displayLookLock);\n')
locked = ao[at:ao.find('\n  }\n', at)] if at >= 0 else ''
need(all(x in locked for x in ('    m_displayEdid = edid;\n', '    SetDVConverterDisplay(edid);\n',
                               '    m_dvEdidUnread = false;\n', '    m_edidWaitSpent = false;\n',
                               '    m_displayGone = false;\n', '    m_lookHotplugs = ')) and
     ao.count('m_displayEdid') == 1 and ao.count('m_lookHotplugs') == 1,
     'a move to another output sets what the looks keep of the display under their lock, and the next absence '
     'may be waited for')
cd = body(g, 'bool CWinSystemGbm::CheckDisplayChange(bool& another)')
need('  if (outcome.read)\n  {\n    m_dvEdidUnread = false;\n'
     '    // (an EDID was read: the next absence may be waited for again)\n    m_edidWaitSpent = false;\n  }\n' in cd,
     'every look that reads an EDID lets the next absence be waited for')
need('    m_dvEdidUnread = false;\n    m_edidWaitSpent = false;\n' in body(g, 'void CWinSystemGbm::AdoptDisplayAfterHotplug('),
     'so does the look after a hot-plug event')
# (2.0) a look that reads nothing of the output
need(before(cd, '  const unsigned int hotplugsBefore = m_lookHotplugs;\n  m_lookHotplugs = hotplugs;\n',
            '  if (!probed)\n') and
     '*connector->GetConnectorId());\n  const int lookError = errno;\n' in cd,
     'the hot-plug events heard before the look are kept, and the error of the read')
need('  if (!probed)\n  {\n    m_lookHotplugs = hotplugsBefore;\n    if (!m_dvEdidUnread.exchange(true))\n' in cd and
     before(cd, '                strerror(lookError));\n    return false;\n  }\n', '  const uint32_t edidProperty'),
     'a look that reads nothing leaves its hot-plug event unseen and blocks native output as an EDID not read')

print('EDIDRETURN-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
