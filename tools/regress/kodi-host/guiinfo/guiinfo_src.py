#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# guiinfo_src.py <Kodi tree>: the infos read on other threads hold the frame move guard where they read the interface
# (GUIInfoWindowsLock.h), in the source, of which tools/regress/conc/guiinfo.sh runs a few: every info of the
# controls provider is in IsWindowsInfo(), the list of those another thread is let through, and its GetLabel(),
# GetInt() and GetBool() take the guard before their switch; in the other providers and in CGUIInfoManager every
# read of the windows, the dialogs, the focused item of a container, the slide show or the display comes after the
# guard is taken, in its case or its function; a Python thread lets its interpreter lock go before it waits for the
# guard, and takes it again after it lets the guard go; and the main thread lets other threads in while it waits for
# a script to stop and for the writer of a setting (CFrameMoveGuardExit).
# Prints FAIL lines and GUIINFO-SRC PASSED or FAILED (n) last.
import glob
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


def cases(text):
    return set(re.findall(r'^\s*case ([A-Z][A-Z0-9_]*):', text, re.M))


# the controls provider: its own infos only, with the guard held for all of them
gc = read('xbmc/guilib/guiinfo/GUIControlsGUIInfo.cpp')
listed = cases(body(gc, 'bool IsWindowsInfo(int info)'))
given = set()
for f in ('GetLabel', 'GetInt', 'GetBool'):
    b = body(gc, 'bool CGUIControlsGUIInfo::%s(' % f)
    given |= cases(b)
    head = b[:b.find('  switch (')] if '  switch (' in b else ''
    need(re.search(r'const bool otherThread = CGUIInfoWindowsLock::Needed\(\);\n'
                   r'\s*if \(otherThread && !IsWindowsInfo\(info\.GetInfo\(\)\)\)\n\s*return false;\n'
                   r'\s*const CGUIInfoWindowsLock windowsLock\(otherThread\);\n', head) is not None,
         'CGUIControlsGUIInfo::%s() holds the guard on another thread from before its switch, for its own infos only'
         % f)
need(len(given) > 0 and listed == given,
     'IsWindowsInfo() lists the infos of the controls provider, %d (%d listed; not listed: %s; listed and not given: '
     '%s)' % (len(given), len(listed), ' '.join(sorted(given - listed)) or 'none',
              ' '.join(sorted(listed - given)) or 'none'))

# the other providers and CGUIInfoManager: each read of the interface after the guard is taken in its case or its
# function (the scan goes up from the read to the guard, and stops at a case, a default or a function's brace)
READ = re.compile(r'GetWindowManager\(\)|GetGfxContext\(\)|GetWinSystem\(\)|GetSlideShowDelegator\(\)|'
                  r'GUIINFO::(GetMediaWindow|GetWindow|GetActiveContainer|GetCurrentListItem)\(')
# (a lock declared but not taken, std::optional, holds nothing until its emplace())
HELD = re.compile(r'CGUIInfoWindowsLock windowsLock[;(]|windowsLock\.emplace\(\);')
STOP = re.compile(r'^\s*(case [^:]+|default):|^\{')
files = sorted(os.path.relpath(p, K) for p in glob.glob(os.path.join(K, 'xbmc/guilib/guiinfo/*GUIInfo.cpp')))
files = [f for f in files if not f.endswith('/GUIControlsGUIInfo.cpp')]
files += ['xbmc/pvr/guilib/guiinfo/PVRGUIInfo.cpp', 'xbmc/GUIInfoManager.cpp']
# (the files with reads of the interface: a read that the pattern no longer finds is not taken for no read)
reading = {'PicturesGUIInfo.cpp', 'PlayerGUIInfo.cpp', 'SystemGUIInfo.cpp', 'VideoGUIInfo.cpp',
           'VisualisationGUIInfo.cpp', 'PVRGUIInfo.cpp', 'GUIInfoManager.cpp'}
# (no info runs these: they change the list of the providers, with the graphics context held, on the thread that
# registers one)
NOT_INFOS = {'xbmc/GUIInfoManager.cpp': ('void CGUIInfoManager::RegisterInfoProvider(',
                                         'void CGUIInfoManager::UnregisterInfoProvider(')}
total = 0
for f in files:
    text = read(f)
    for head in NOT_INFOS.get(f, ()):
        b = body(text, head)
        need(b != '', '%s: %s...) is there' % (f, head))
        text = text.replace(b, '\n' * b.count('\n'), 1) if b else text
    lines = text.split('\n')
    reads, bare = 0, []
    for i, line in enumerate(lines):
        if not READ.search(line) or line.lstrip().startswith('//'):
            continue
        reads += 1
        held = False
        for j in range(i, -1, -1):
            if HELD.search(lines[j]):
                held = True
                break
            if j < i and STOP.search(lines[j]):
                break
        if not held:
            bare.append('%d: %s' % (i + 1, line.strip()[:80]))
    total += reads
    if reads or os.path.basename(f) in reading:
        need(reads > 0 and not bare, '%s: %d reads of the interface, each with the guard held%s'
             % (f, reads, (': not ' + '; '.join(bare)) if bare else ''))
need(total >= 30, 'reads of the interface found in the providers: %d' % total)

# the interpreter lock of a Python thread: let go while it waits for the guard, taken again after the guard
ap = read('xbmc/application/Application.cpp')
need(re.search(r'm_languageHook = XBMCAddon::LanguageHook::GetLanguageHook\(\);\n\s*if \(m_languageHook\)\n'
               r'\s*m_languageHook->DelayedCallOpen\(\);\n\s*g_application\.LockFrameMoveGuard\(\);',
               body(ap, 'void CFrameMoveGuardLock::Lock()')) is not None,
     'CFrameMoveGuardLock: a Python thread lets its interpreter lock go before it waits for the guard')
need(re.search(r'g_application\.UnlockFrameMoveGuard\(\);[^}]*m_languageHook->DelayedCallClose\(\);',
               body(ap, 'void CFrameMoveGuardLock::Unlock()'), re.S) is not None,
     'CFrameMoveGuardLock: it takes its interpreter lock again after it lets the guard go')

# the main thread lets other threads in while it waits for one of them
need(re.search(r'const CFrameMoveGuardExit letOthersIn;\n\s*return m_stoppedEvent\.Wait\(',
               body(read('xbmc/interfaces/python/PythonInvoker.cpp'), 'bool CPythonInvoker::stop(')) is not None,
     'CPythonInvoker::stop(): the main thread lets other threads in while it waits for the script')
need(re.search(r'while \(!tryLock\(\)\)\n\s*\{[^}]*const CFrameMoveGuardExit letOthersIn;',
               body(read('xbmc/settings/SettingsBase.cpp'), 'void WaitForWriter('), re.S) is not None,
     'WaitForWriter(): the main thread lets other threads in while it waits for the writer of a setting')

print('GUIINFO-SRC PASSED' if not fails else 'GUIINFO-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
