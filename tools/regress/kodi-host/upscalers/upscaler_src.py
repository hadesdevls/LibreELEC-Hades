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
# settings are in the settings, at the expert level, in the list of the reset that puts them back to their defaults;
# (2.0) the size the choice takes is the largest drawn lately (CDrawnSize), a picture still interlaced is not upscaled,
# and an interlaced video of 25 or 29.97 frames counts as 50 or 59.94 whatever its deinterlacing (at half rate it takes
# the setting above 30 fps: no picture is lost, and only where that setting is not the same as the others).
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
ma = body(lr, 'void CLinuxRendererGLES::ManageRenderArea(')
need(re.search(r'm_upscaleDrawn\.Drawn\(m_destRect\.Width\(\), m_destRect\.Height\(\),\s*std::chrono::duration_cast<std::chrono::milliseconds>\(\s*'
               r'std::chrono::steady_clock::now\(\)\.time_since_epoch\(\)\)\s*\.count\(\)\);\s*'
               r'm_upscaleDestWidth = m_upscaleDrawn\.Width\(\);\s*m_upscaleDestHeight = m_upscaleDrawn\.Height\(\);', ma)
     is not None,
     'the choice takes the largest size drawn lately (CDrawnSize), not the size of the last draw')
wu = body(lr, 'bool CLinuxRendererGLES::WantsUpscale(')
need(re.search(r'else if \(picture\.iFlags & DVP_FLAG_INTERLACED\)\s*no = "the picture is interlaced";', wu) is not None,
     'a picture still interlaced (deinterlaced by the renderer, or not at all) is not upscaled')
pv = read('xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp')
need(re.search(r'double config_framerate = m_bFpsInvalid \? 0\.0 : m_fFrameRate;\s*(//[^\n]*\n\s*)*'
               r'if \(m_processInfo\.GetVideoInterlaced\(\) && !m_filmCadence\)\s*\{\s*'
               r'if \(MathUtils::FloatEquals\(config_framerate, 25\.0, 0\.02\)\)\s*config_framerate = 50\.0;\s*'
               r'else if \(MathUtils::FloatEquals\(config_framerate, 29\.97, 0\.02\)\)\s*config_framerate = 59\.94;', pv)
     is not None and
     re.search(r'm_renderManager\.Configure\(\*pPicture, static_cast<float>\(config_framerate\)', pv) is not None,
     'an interlaced video of 25 or 29.97 frames counts as 50 or 59.94, whatever its deinterlacing: deinterlaced at half '
     'rate it takes the setting above 30 fps, the side where no picture is lost')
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
