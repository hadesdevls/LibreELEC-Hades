#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

"""Measure the same captured output and profile comparison as the analyzer."""

from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
out = Path(sys.argv[2])
xbmc = root / 'xbmc'
vr = xbmc / 'cores/VideoPlayer/VideoRenderers'
bridge = root / 'tools/dvbridge'
subprocess.run([sys.executable, '-I', '-B', str(Path(__file__).with_name('scopedrawer_gen.py')),
                str(root), str(out)], check=True)


def block(src, head, end='\n}'):
    if src.count(head) != 1:
        raise ValueError(head)
    start = src.index(head)
    return src[start:src.index(end, start) + len(end)] + '\n'


display = (xbmc / 'utils/DisplayInfo.h').read_text()
render = (bridge / 'dvbridge_render.h').read_text()
mapping = (bridge / 'dvbridge_placebo.h').read_text()
types = 'namespace KODI::UTILS {\n'
types += block(display, 'enum class Eotf\n', '\n};') + block(display, 'enum class Colorimetry\n', '\n};') + '}\n'
types += block(render, 'struct dvbridge_view {', '\n};') + block(render, 'struct dvbridge_picture_info {', '\n};')
for name in ('gamut', 'target', 'curve'):
    types += block(mapping, 'enum dvbridge_hdr10_' + name + ' {', '\n};')
# (3.0: the curve by hand is part of it)
shape = (bridge / 'dvbridge_shape.h').read_text()
types += next(l for l in shape.split('\n') if l.startswith('#define DVBRIDGE_SHAPE_POINTS ')) + '\n'
types += block(shape, 'struct dvbridge_shape {', '\n};')
types += block(mapping, 'struct dvbridge_hdr10_mapping {', '\n};')
(out / 'scopesdr_types.inc').write_text(types)

service = (vr / 'HadesScopesService.cpp').read_text()
window = (xbmc / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
metadata = (xbmc / 'rendering/capture/CaptureMetadata.cpp').read_text()
code = 'namespace KODI::RENDERING::CAPTURE {\n'
code += block(metadata, 'ImageColorMetadata GetOutputColorMetadata(') + '}\n'
code += 'namespace KODI::WINDOWING::GBM {\n'
code += block(window, 'std::optional<std::pair<float, float>> CWinSystemGbmGLESContext::DrawnSdrTarget(') + '}\n'
code += block(window, 'HADES_SCOPES::Signal AsideSignalOf(')
code += block(service, 'Signal OutputSignal(')
(out / 'scopesdr_signal.inc').write_text(code)
