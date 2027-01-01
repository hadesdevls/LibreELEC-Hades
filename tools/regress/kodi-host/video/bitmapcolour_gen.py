#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The light, the saturation and the pixels of a picture subtitle, cut out of Kodi, for bitmapcolour_test.cpp."""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

tree, out = Path(sys.argv[1]), Path(sys.argv[2])
read = lambda name: (tree / 'xbmc' / name).read_text(encoding='utf-8')
V = 'cores/VideoPlayer/'
util, gles = read(V + 'VideoRenderers/OverlayRendererUtil.cpp'), read(V + 'VideoRenderers/OverlayRendererGLES.cpp')
getters, keys = read('settings/SubtitlesSettings.cpp'), read('settings/Settings.h')
player, subtitle = read(V + 'VideoPlayer.cpp'), read(V + 'VideoPlayerSubtitle.cpp')
renderer = read(V + 'VideoRenderers/OverlayRenderer.cpp')


def cut(text, start, end, more=''):
    assert text.count(start) == 1, start
    i = text.index(start)
    return text[i:text.index(end, i)] + more


def function(text, start):
    return cut(text, start, '\n}\n', '\n}\n')


# every picture that the decoder of a subtitle gives says what its video is, as it says which stream it is of
marks = re.findall(r'(\w+)->SetSubtitleStream\(m_subtitleStream\);\n\s*(.*)\n', subtitle)
assert len(marks) == 3 and all(b == a + '->SetOfHdrVideo(m_hdrVideo);' for a, b in marks), marks
# a change of any of the four makes the textures again, at once
callback = cut(getters, 'm_settings->RegisterCallback(', '});')
reset = cut(read('settings/DisplaySettings.cpp'), 'constexpr std::string_view HADES_RESET[] = {', '};')
xml = ET.parse(tree / 'system/settings/settings.xml')
names = ['subtitles.hadesbitmap' + n for n in ('brightness', 'saturation', 'brightnesshdr', 'saturationhdr')]
order = [s.get('id') for s in xml.findall(".//category[@id='subtitles']/group/setting")]
assert [n for n in order if n in names] == names
for n, default in zip(names, (100, 100, -1, -1)):
    s, = xml.findall(".//setting[@id='%s']" % n)
    assert s.get('type') == 'integer' and int(s.findtext('default')) == default, n
    assert reset.count('"%s"' % n) == 1, n
    assert callback.count('CSettings::SETTING_%s,' % n.replace('.', '_').upper()) == 1, n
    if default < 0:
        assert s.findtext('constraints/options') == 'bitmapsubtitlesinhdr' and s.find('control').get('type') == 'list'
assert read('settings/Settings.cpp').count('"bitmapsubtitlesinhdr"') == 2

(out / 'bitmapcolour_keys.h').write_text(''.join(
    re.search(r'  static constexpr auto SETTING_%s\s*=\s*"[^"]*";\n' % n.replace('.', '_').upper(), keys)[0]
    for n in names), encoding='utf-8')
(out / 'bitmapcolour_settings.h').write_text(
    function(getters, 'int CSubtitlesSettings::GetBitmapBrightnessPerc(') +
    function(getters, 'int CSubtitlesSettings::GetBitmapSaturationPerc(') +
    function(getters, 'void CSubtitlesSettings::SettingOptionsBitmapInHdrFiller('), encoding='utf-8')
(out / 'bitmapcolour_util.h').write_text(
    cut(util, 'static uint32_t build_rgba(int a, int r, int g, int b, bool mergealpha)', '#define clamp(x)') +
    cut(util, 'static void LimitPremultiplied(', 'void convert_rgba(const CDVDOverlaySpu& o,') +
    function(util, 'float BitmapSubtitleLight(') + function(util, 'float BitmapSubtitleSaturation(') +
    function(util, 'void AdjustColours('), encoding='utf-8')
(out / 'bitmapcolour_video.h').write_text(
    cut(player, '        const CDVDStreamInfo& video = m_CurrentVideo.hint;\n        m_VideoPlayerSubtitle->SetHdrVideo(',
        '      }\n'), encoding='utf-8')
(out / 'bitmapcolour_change.h').write_text(
    cut(renderer, '  const std::array<int, 4> bitmapColour{', '  if (resetPosition)\n'), encoding='utf-8')
(out / 'bitmapcolour_upload.h').write_text(
    cut(gles, '    m_pma = !!USE_PREMULTIPLIED_ALPHA;\n    const bool limitedRange',
        '\n  }\n\n  glBindTexture(GL_TEXTURE_2D, 0);'), encoding='utf-8')
shader = (tree / 'system/shaders/GLES/2.0/gles_shader_texture_noblend.frag').read_text()
(out / 'bitmapcolour_shader.h').write_text('R"GLSL(' + shader[shader.index('#version 100'):] + ')GLSL"', encoding='utf-8')
print('ok')
