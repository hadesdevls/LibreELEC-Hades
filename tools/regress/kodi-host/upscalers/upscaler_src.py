#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# upscaler_src.py <Kodi tree>: the rules of the upscalers of 2.0 in the source, what upscaler_choice_test.cpp cannot
# run: the renderer and the player information read the setting for videos above 30 frames per second and give the
# choice the rate (the renderer: the one of the render manager, or the one of Configure() until it gives one, as
# UpscaleSettings() and UpscaleFps() give them, also to a change of the settings while it plays; the
# player information: the one of the data cache), and the player information knows which setting it is; the player
# reads the folder of animation when a file opens and takes a video in it as animation, also with no genre; both
# settings are in the settings, at the expert level, in the list of the reset that puts them back to their defaults.
# Prints FAIL lines and UPSCALER-SRC PASSED or FAILED (n) last.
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


lr = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
um = body(lr, 'int CLinuxRendererGLES::UpscaleMethod(')
us = body(lr, 'KODI::UPSCALER::Settings CLinuxRendererGLES::UpscaleSettings(')
uf = body(lr, 'float CLinuxRendererGLES::UpscaleFps(')
need('s.fast = settings->GetInt(CSettings::SETTING_VIDEOPLAYER_HADESUPSCALERFAST);' in us and
     re.search(r'return m_fps > 0\.0f \? m_fps : m_upscaleConfigFps\.load\(', uf) is not None and
     re.search(r'U::Choose\(UpscaleSettings\(\),[^;]*PlayingAnimation\(\)\.load\([^)]*\), UpscaleFps\(\), from\);', um,
               re.S) is not None,
     'the renderer reads the setting for videos above 30 fps and gives the choice the rate')
cf = body(lr, 'bool CLinuxRendererGLES::Configure(')
need('m_upscaleConfigFps.store(fps, std::memory_order_relaxed);' in cf,
     'Configure() keeps the rate it is given for the choice')

vs = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
sn = body(vs, 'bool UpscalerSettingNow(')
need('s.fast = settings->GetInt(CSettings::SETTING_VIDEOPLAYER_HADESUPSCALERFAST);' in sn and
     re.search(r'cache\.GetVideoFps\(\), &from\);', sn) is not None and
     re.search(r'case U::From::FAST:\n\s*id = CSettings::SETTING_VIDEOPLAYER_HADESUPSCALERFAST;', sn) is not None,
     'the player information reads the same setting with the rate of the video, and names it')

vp = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
need(re.search(r'settings->GetString\(CSettings::SETTING_VIDEOPLAYER_HADESUPSCALERANIMEFOLDER\)', vp) is not None and
     re.search(r'InFolder\(m_item\.GetPath\(\), folder\) \|\|\s*KODI::UPSCALER::InFolder\(m_item\.GetDynPath\(\), folder\)',
               vp) is not None and 'PlayingAnimation().store(byGenre || byFolder);' in vp,
     'the player takes a video in the folder of animation as animation')

st = read('system/settings/settings.xml')
for sid, kind in (('videoplayer.hadesupscalerfast', 'integer'), ('videoplayer.hadesupscaleranimefolder', 'path')):
    m = re.search(r'<setting id="%s" type="%s".*?</setting>' % (re.escape(sid), kind), st, re.S)
    need(m is not None and '<level>3</level>' in m.group(0) and
         ('<default>-1</default>' if kind == 'integer' else '<default></default>') in m.group(0),
         '%s: a setting for experts, by default %s' % (sid, 'the same as the others' if kind == 'integer' else 'empty'))
ds = read('xbmc/settings/DisplaySettings.cpp')
need('    "videoplayer.hadesupscalerfast",\n    "videoplayer.hadesupscaleranimefolder",\n' in ds,
     'the reset of the settings of Hades puts both back')

print('UPSCALER-SRC PASSED' if not fails else 'UPSCALER-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
