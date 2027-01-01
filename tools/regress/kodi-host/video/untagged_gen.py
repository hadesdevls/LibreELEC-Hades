# SPDX-License-Identifier: GPL-2.0-or-later
"""Collect only the Hades HDR-to-SDR policy and the VAAPI presentation bodies under test."""
from pathlib import Path
import sys

def piece(src, start, end='\n}\n'):
    assert src.count(start) == 1, start
    a = src.index(start)
    return src[a:src.index(end, a)+len(end)] + '\n'

def generate(k, w):
    def read(rel):
        return (k/rel).read_text()
    h = read('xbmc/cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h')
    va = read('xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.cpp')
    gl = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
    ctx = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
    header = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.h')
    (w/'peak_discard.inc').write_text(piece(header, '  void DiscardScenePicture()', '\n  }\n'))
    va_header = read('xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.h')
    (w/'peak_timing.inc').write_text(
        piece(header, '  struct\n  {\n    struct Requests\n', '\n  } m_sceneTiming;\n'))
    (w/'peak_decisions.inc').write_text(
        piece(va_header, '  struct\n  {\n    unsigned int video{}, decisions{}, returned{}, reused{};',
              '\n  } m_peakWindow;\n'))
    settings = read('xbmc/cores/VideoSettings.h')
    (w/'peak_policy.inc').write_text(
        piece(settings, 'constexpr bool IsReferenceToneMapMethod(')
        + 'namespace DVBRIDGE {\n'
        + piece(h, 'constexpr int CONVERSION_NOT_ASKED =', ';\n')
        + piece(h, 'constexpr int SOURCE_MAX_WIDTH =', ';\n')
        + piece(h, 'constexpr int SOURCE_MAX_HEIGHT =', ';\n')
        + piece(h, 'constexpr bool SourceFitsRaster(')
        + piece(h, 'constexpr bool PlainMappingEligible(')
        + piece(h, 'constexpr bool UsablePeak(')
        + piece(h, 'class MeasuredFilmPeak\n', '\n};\n')
        + '}\n')
    (w/'peak_route.inc').write_text(
        piece(ctx, 'bool DVBRIDGE::WantsPlainMapping(')
        + piece(gl, 'bool CLinuxRendererGLES::WantsPlainMapping(')
        + piece(ctx, 'void CWinSystemGbmGLESContext::FilmPeakInto(')
        + piece(ctx, 'void CWinSystemGbmGLESContext::SceneCollectMeasurements(')
        + piece(ctx, 'constexpr uint64_t FIRST_MEASUREMENT_NS =', ';\n')
        + piece(ctx, 'void CWinSystemGbmGLESContext::SceneOf(')
        + piece(va, 'bool CRendererVAAPIGLES::CanConvertDV(')
        + piece(va, 'template<typename Planes>\nbool PlanesOf(')
        + piece(va, 'template<typename Buffer>\ndvbridge_plain PlainColourOf(')
        + piece(va, 'bool CRendererVAAPIGLES::CanMeasureScene(')
        + piece(va, 'int CRendererVAAPIGLES::RenderPlainMapping('))
    s = read('tools/dvbridge/dvbridge_measured.c')
    src = '#include "dvbridge_measured.h"\n'
    src += s[s.index('#include <math.h>'):s.index('void dvbridge_measured_window(')]
    src += s[s.index('void dvbridge_measured_add('):s.index('bool dvbridge_measured_take_cut(')]
    (w/'peak_queue.c').write_text(src)

if __name__ == '__main__':
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
