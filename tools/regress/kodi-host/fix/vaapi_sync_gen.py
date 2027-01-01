#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Build VA surface callbacks with controlled clocks and driver results."""
from pathlib import Path
import sys

tree, out = map(Path, sys.argv[1:])
video = tree / 'xbmc/cores/VideoPlayer/DVDCodecs/Video'
source = (video / 'VAAPI.cpp').read_text()
header = (video / 'VAAPI.h').read_text()
codec = (video / 'DVDVideoCodecFFmpeg.cpp').read_text()
fel = (tree / 'tools/dvbridge/dvbridge_fel.c').read_text()
fel_h = (tree / 'tools/dvbridge/dvbridge_fel.h').read_text()


def take(text, start, end='\n}\n', include_end=True):
    if text.count(start) != 1:
        raise ValueError(f'Expected one {start!r}')
    a = text.index(start)
    return text[a:text.index(end, a) + (len(end) if include_end else 0)]


def write(name, *pieces):
    (out / (name + '.inc')).write_text('\n'.join(pieces) + '\n')


write('va_sync_fel_api',
      'struct dvbridge_fel;',
      take(fel_h, 'struct dvbridge_fel_surfaces {', '\n};\n'),
      take(fel_h, 'struct dvbridge_fel_sync {', '\n};\n'),
      take(fel_h, 'void dvbridge_fel_surface_counts(', ';'),
      take(fel_h, 'void dvbridge_fel_sync_counts(', ';'))
write('va_sync_fel',
      'struct dvbridge_fel {',
      take(fel, '    AVBufferRef *surfaces;', '    bool surface_waiting;'),
      '};',
      take(fel, 'struct surface_count {', '\n};\n'),
      *(take(fel, name) for name in (
          'static unsigned surfaces_live(', 'static void surface_released(',
          'static void sync_reused(', 'static int counted_buffer(',
          'void dvbridge_fel_surface_counts(', 'void dvbridge_fel_sync_counts(',
          'static bool fixed_pool_vendor(')))
write('va_sync_types',
      take(header, 'struct SurfaceSyncErrors\n{', '\n};\n'),
      take(header, 'class CVideoSurfaces\n{', '\n};\n'),
      take(source, 'std::atomic<bool> g_hevcFullPool', 'constexpr int HEVC_STARVED_FRAMES = 600;'))
write('va_sync_log',
      take(codec, '  dvbridge_fel_surfaces surfaces{};', '  m_dvNotDecoded = 0;', False))
get_buffer = take(source, 'int CDecoder::FFGetBuffer(')
# The callback's flags are required by FFmpeg and unused by Kodi.
get_buffer = get_buffer.replace('int flags)', '[[maybe_unused]] int flags)')
# What the output does with a picture, as the state machine does it: a function of its own here.
step = take(source, '    case O_TOP_CONFIGURED_OUTPUT:\n', '        default:\n', False)
step = 'void COutput::OutputStep()\n{\n' + take(step, '          if (!m_bufferPool->processedPics.empty())', '          m_extTimeout = 0ms;\n') + '}\n'
clock = 'std::chrono::steady_clock::now()'
if get_buffer.count(clock) != 2:
    raise ValueError('Expected both timestamps around decoder reuse')
write('va_sync_methods',
      take(source, 'constexpr unsigned int MISSING_PICTURES_LIMIT', ';\n'), step,
      take(source, '#define SURFACE_USED_FOR_REFERENCE', 'bool CVideoSurfaces::HasRefs()', False),
      get_buffer.replace(clock, 'TestNow()'),
      *(take(source, name) for name in (
          'void CDecoder::FFReleaseBuffer(', 'void CDecoder::Close(',
          'void SurfaceSyncErrors::Report(', 'void COutput::OnExit(',
          'CVaapiRenderPicture* COutput::ProcessPicture(', 'void COutput::ReleaseProcessedPicture(',
          'void COutput::ProcessReturnPicture(', 'void COutput::ProcessReturnProcPicture(')))
