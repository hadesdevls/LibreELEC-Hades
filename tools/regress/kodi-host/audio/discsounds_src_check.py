#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""discsounds_src_check.py <kodi tree>: the sounds that a Blu-ray disc has for the buttons of its menu reach the audio
engine, checked in the source of the input stream (DVDInputStreamBluray.cpp); how the engine plays them is measured by
engine_disc.cpp.
- the event of libbluray plays the sound of its number, and goes no further into the events that follow it;
- a sound is asked of the disc once, whether it has it or not, and given to the engine with its channels and rate;
- they are read as a menu opens, and let go when the disc is closed, before libbluray.
One line per check, "ok: <check>" or "FAIL: <check>: <why>", then DISCSOUNDS-SRC PASSED or DISCSOUNDS-SRC FAILED."""
import os
import re
import sys

src = open(os.path.join(sys.argv[1], 'xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp'),
           encoding='utf-8').read()
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def body(head):
    i = src.find(head)
    if i < 0:
        return ''
    i = src.index('{', i)
    depth = 0
    for j in range(i, len(src)):
        depth += (src[j] == '{') - (src[j] == '}')
        if depth == 0:
            return src[i:j + 1]
    return ''


def case(name):
    m = re.search(r'\n  case %s:\n(.*?)(?=\n  case )' % name, src, re.S)
    return m.group(1) if m else ''


effect = case('BD_EVENT_SOUND_EFFECT')
check('the event plays the sound of its number', 'GetMenuSound(m_event.param)' in effect and
      re.search(r'if \(sound\)\s+sound->Play\(\);\s+break;', effect), 'BD_EVENT_SOUND_EFFECT does not play and end')
check('they are read as a menu opens', re.search(r'if \(m_menu\)\s+GetMenuSound\(0\);', case('BD_EVENT_MENU')),
      'BD_EVENT_MENU does not ask for them')
get = body('IAESound* CDVDInputStreamBluray::GetMenuSound(unsigned int id)')
check('a sound is asked of the disc once', 'm_menuSounds.find(id)' in get and
      0 <= get.find('m_menuSounds[id]') < get.find('bd_get_sound_effect('),
      'GetMenuSound() does not keep what it asked for')
check('it has the channels and the rate that the disc gives it',
      re.search(r'effect\.num_frames\)\s*\*\s*effect\.num_channels\),\s*effect\.num_channels, MENU_SOUND_RATE\)', get) and
      'MENU_SOUND_RATE{48000}' in src, 'GetMenuSound() gives the engine others')
close = body('void CDVDInputStreamBluray::Close()')
check('they go before the disc is closed', 0 <= close.find('m_menuSounds.clear()') < close.find('bd_close(m_bd)'),
      'Close() does not let them go first')
print('DISCSOUNDS-SRC FAILED' if fails else 'DISCSOUNDS-SRC PASSED')
sys.exit(1 if fails else 0)
