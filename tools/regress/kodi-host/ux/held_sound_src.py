# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# held_sound_src.py <Kodi tree>: in the source (taking what has the focus needs Kodi's GUI), that a repeat of a held key
# plays its click only when it changed what one sees (issue #49, xbmc/input/HeldActionSound.h): in
# CInputManager::ExecuteInputAction(), the held branch takes the state before the action and plays the sound only when
# HeldActionPlaysSound() says so with the state after it; the first press still plays it before the action, as Kodi;
# and the state reads a list's selected item and any other control's description. It was: "if (bResult && gui)", a
# click for every repeat taken. Prints FAIL lines and HELD-SOUND-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


src = open(os.path.join(K, 'xbmc/input/InputManager.cpp'), encoding='utf-8').read()
at = src.find('bool CInputManager::ExecuteInputAction(const CAction& action)')
need(at >= 0, 'CInputManager::ExecuteInputAction() is there')
body = src[at:src.find('\n}\n', at)] if at >= 0 else ''
held = body[body.find('if (action.GetHoldTime())'):body.find('  else\n')]
need('if (action.GetHoldTime())' in body, 'the held branch is there')
b = held.find('before =')
o = held.find('bResult = g_application.OnAction(action);')
p = held.find('PlayActionSound(action)')
need(0 <= b < o, 'the held branch takes the state before the action')
need(re.search(r'HeldActionPlaysSound\(bResult,\s*before,\s*GuiFocus\(\*gui\)\)', held) is not None,
     'the held branch plays the sound only as HeldActionPlaysSound() says, with the state after the action')
need(0 <= o < p, 'the held branch plays it after the action')
need(re.search(r'if \(bResult && gui\)\s*\n\s*gui->GetAudioManager\(\)\.PlayActionSound', held) is None,
     'no click for every repeat taken (the rule before)')
rest = body[body.find('  else\n'):]
need(rest.find('PlayActionSound(action)') >= 0 and
     rest.find('PlayActionSound(action)') < rest.find('bResult = g_application.OnAction(action);'),
     'the first press still plays its sound before the action')
fn = src[src.find('KODI::INPUT::GuiFocusState GuiFocus(CGUIComponent& gui)'):]
fn = fn[:fn.find('\n}\n')]
need('GetActiveWindowOrDialog()' in fn, 'the state has the window or dialog on top')
need('GetFocusedControl()' in fn, 'the state has the control with the focus')
need(re.search(r'dynamic_cast<const CGUIBaseContainer\*>\(control\)\)\s*\n\s*state\.item = list->GetSelectedItem\(\);', fn)
     is not None, 'the state of a list is its selected item')
need('state.text = control->GetDescription();' in fn, 'the state of any other control is what it shows')
need(re.search(r'std::unique_lock<CCriticalSection> lock\(winSystem->GetGfxContext\(\)\);', fn) is not None,
     'the state is taken under the lock of the graphics context, as the window manager reads its windows')
print('HELD-SOUND-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
