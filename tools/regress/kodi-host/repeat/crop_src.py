#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the connections between the scaler tested on GLES and its callers."""
from pathlib import Path
import re
import sys


def code(name):
    text = (directory / name).read_text(encoding='utf-8')
    return ' '.join(re.sub(r'//[^\n]*|/\*.*?\*/', '', text, flags=re.S).split())


def ordered(text, *parts):
    for part in parts:
        _, sep, text = text.partition(part)
        if not sep:
            return False
    return True


directory = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/VideoRenderers'
cpp = code('LinuxRendererGLES.cpp')
shader = code('VideoShaders/VideoFilterShaderGLES.cpp')
header = code('VideoShaders/VideoFilterShaderGLES.h')
first, _, second = cpp.split('void CLinuxRendererGLES::RenderToFBO(')[-1].partition(
    'void CLinuxRendererGLES::RenderFromFBO()')
second = second.split('void CLinuxRendererGLES::')[0]
checks = [
    ('intermediate extent',
     ordered(first,
             'm_fbo.width *= planes[0].pixpertex_x;', 'm_fbo.height *= planes[0].pixpertex_y;',
             'const Shaders::GLES::CFilterExtent width(m_fbo.width);',
             'const Shaders::GLES::CFilterExtent height(m_fbo.height);',
             'vert[1][0] = vert[2][0] = width.Span();', 'vert[2][1] = vert[3][1] = height.Span();')),
    ('all three planes',
     ordered(first, 'for (int i = 0; i < 3; i++)', 'const auto& rect = planes[i].rect;',
             'tex[i][1][0] = tex[i][2][0] = width.End(rect.x1, rect.x2);',
             'tex[i][2][1] = tex[i][3][1] = height.End(rect.y1, rect.y2);', 'glDrawElements(')),
    ('limits before sampling',
     ordered(second, 'SetWidth(m_sourceWidth);', 'SetHeight(m_sourceHeight);',
             'SetDrawnSize(m_fbo.width, m_fbo.height);', 'm_pVideoFilterShader->Enable();')),
    ('picture coordinates',
     ordered(second, 'float imgwidth = m_fbo.width / m_sourceWidth;',
             'float imgheight = m_fbo.height / m_sourceHeight;')),
    ('dimensions kept',
     'void SetDrawnSize(float w, float h) { m_drawnWidth = w; m_drawnHeight = h; }' in header),
    ('uniform bound',
     'm_hPadding = glGetUniformLocation(ProgramHandle(), "m_padding");' in shader),
    ('limits on both axes',
     ordered(shader, 'bool ConvolutionFilterShader::OnEnabled()',
             'glUniform2f(m_hPadding, CFilterExtent::Padding(m_drawnWidth, m_width, m_stepX), '
             'CFilterExtent::Padding(m_drawnHeight, m_height, m_stepY));')),
    ('capture extent',
     'ReadTextureCorner(m_fbo.fbo.Texture(), static_cast<unsigned int>(std::lround(m_fbo.width)), '
     'static_cast<unsigned int>(std::lround(m_fbo.height)), buffer)' in cpp),
]
failed = 0
for index, (name, passed) in enumerate(checks, 1):
    failed += not passed
    print(f'{"ok" if passed else "FAIL"}: {index} {name}')
print(f'CROP-SRC {len(checks)} cases, {failed} failed')
sys.exit(int(bool(failed)))
