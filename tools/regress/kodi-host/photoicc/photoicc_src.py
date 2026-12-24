#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What building Kodi with lcms2 reaches: the photos, and the colour management of video of the OpenGL and Direct3D
renderers, which the image's renderer (OpenGL ES) has no setting for and no call to. A file more that asks for lcms2
has to be looked at for the video.

usage: photoicc_src.py <tree>"""

from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

TREE = Path(sys.argv[1])
V = 'xbmc/cores/VideoPlayer/VideoRenderers/'
KNOWN = {
    'xbmc/guilib/FFmpegImage.cpp',
    'xbmc/guilib/test/TestFFmpegImage.cpp',
    'xbmc/settings/DisplaySettings.cpp',
    'xbmc/settings/SettingConditions.cpp',
    'xbmc/video/dialogs/GUIDialogCMSSettings.cpp',
    V + 'ColorManager.cpp',
    V + 'ColorManager.h',
}
RENDERERS = {V + 'ColorManager.cpp', V + 'ColorManager.h', V + 'LinuxRendererGL.cpp', V + 'LinuxRendererGL.h',
             V + 'windows/RendererBase.cpp', V + 'windows/RendererBase.h'}
# (the names of its modes, for those settings)
SETTINGS = {'xbmc/settings/DisplaySettings.cpp', 'xbmc/video/dialogs/GUIDialogCMSSettings.cpp'}
failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print('FAIL: ' + what)


asks, calls = set(), set()
for path in sorted((TREE / 'xbmc').rglob('*')):
    if path.suffix not in ('.cpp', '.h', '.c', '.in'):
        continue
    text = path.read_text(encoding='utf-8', errors='replace')
    name = path.relative_to(TREE).as_posix()
    if 'HAVE_LCMS2' in text or 'lcms2.h' in text:
        asks.add(name)
    if re.search(r'#include "(cores/VideoPlayer/)?(VideoRenderers/)?ColorManager\.h"', text) and 'wayland' not in name:
        calls.add(name)
check(asks == KNOWN, 'lcms2 is asked for elsewhere: %s' % sorted(asks ^ KNOWN))
calls -= RENDERERS | SETTINGS
check(not calls, 'the colour management of lcms2 is used elsewhere: %s' % sorted(calls))

settings = 0
for setting in ET.parse(TREE / 'system/settings/settings.xml').iter('setting'):
    if re.fullmatch(r'videoscreen\.(cms.*|displayprofile)', setting.get('id', '')):
        settings += 1
        wants = {c.text for c in setting.findall('./requirement/or/condition')}
        check(wants == {'HAS_GL', 'HAS_DX'}, '%s is offered with OpenGL ES: %s' % (setting.get('id'), sorted(wants)))
check(settings == 9, '%d settings of that colour management, not 9' % settings)
print('PHOTOICC-SRC PASSED' if not failed else 'PHOTOICC-SRC FAILED (%d)' % failed)
sys.exit(failed != 0)
