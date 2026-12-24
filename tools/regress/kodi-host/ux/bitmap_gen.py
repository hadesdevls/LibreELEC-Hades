# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Build the bitmap placement path from the Kodi tree being tested. Replace
# texture upload, the settings service, the logger and the window system.
from pathlib import Path
import sys


def part(text, start, end):
    if text.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = text.index(start)
    return text[first:text.index(end, first)]


def function(text, signature):
    return part(text, signature, '\n}\n') + '\n}\n'


def fixture(root):
    video = root / 'cores/VideoPlayer'
    vr = video / 'VideoRenderers'
    ov = video / 'DVDCodecs/Overlay'
    header = (vr / 'OverlayRenderer.h').read_text()
    cpp = (vr / 'OverlayRenderer.cpp').read_text()
    gl = (vr / 'OverlayRendererGLES.cpp').read_text()
    yield '#include "cores/VideoPlayer/VideoRenderers/SubtitleLift.h"\n'
    yield 'namespace KODI::SUBTITLES {\n'
    yield part((root / 'settings/SubtitlesSettings.h').read_text(),
               'enum class Align\n', 'enum class HorizontalAlign')
    yield '}\nnamespace PROJECTOR {\n'
    yield function((root / 'network/ProjectorPolicy.h').read_text(), 'inline double InsetOf(')
    yield '}\n'
    yield function((vr / 'RenderManager.cpp').read_text(), 'bool SubtitleBand(')
    yield 'namespace ACTIVEAREA {\n'
    yield function((vr / 'ActiveAreaZoom.cpp').read_text(), 'float KeptInViewOffset(')
    yield '}\n'
    yield part((ov / 'DVDOverlay.h').read_text(), 'enum DVDOverlayType\n', 'class CDVDOverlay')
    yield 'namespace KODI::VIDEO::SUBTITLES {\n'
    yield function((ov / 'DVDOverlayStereoUtils.cpp').read_text(), 'bool ShouldRenderStereoOverlay(')
    yield '}\n'
    yield function((vr / 'OverlayRendererUtil.cpp').read_text(), 'int GetStereoscopicDepth(')
    yield 'namespace OVERLAY {\n'
    yield part(header, '  struct SRenderState\n', '  void MarkDirty();')
    yield function(cpp, 'OVERLAY::SContentInset MeasureContentInset(')
    # (without what asks the interface for the controls of the player: the test says where they are)
    yield part(cpp, 'struct SBitmapAnchors\n', '/*!\n * \\brief Hades: where the skin says that its controls begin')
    yield ('struct COverlay\n{\n  DVDOverlayStereoView m_stereoView{DVDOverlayStereoView::BOTH};\n'
           '  DVDOverlayType type{DVDOVERLAY_TYPE_IMAGE};\n'
           '  bool IsOverlayType(DVDOverlayType is) const { return type == is; }\n')
    yield part(header, '    enum EAlign\n', '  protected:')
    yield part(header, '    bool IsSquareResolution(', '\n  };')
    yield '\n  void Geometry(const CDVDOverlayImage& o, const CRect& rSource)\n  {\n'
    yield part(gl, '  if (o.source_width > 0 && o.source_height > 0)\n', '\n}\n')
    yield '\n  }\n};\n'
    yield '''struct CRenderer
{
  struct SElement { std::shared_ptr<COverlay> overlay_dvd; };
  std::vector<SElement> m_buffers[1];
  std::shared_ptr<COverlay> Convert(SElement& e) { return e.overlay_dvd; }
  std::optional<CRect> m_subtitleArea;
  CRect m_rs{0, 0, 1920, 1080}, m_rd{m_rs}, m_rv{m_rs};
  std::string m_stereomode;
  std::optional<int> m_subtitlePlaneOffset;
  std::optional<float> m_measuredDepth;
  float m_pictureDepth{0};
  int m_subtitlePosition{1027};
  int m_subtitleVerticalMargin{53};
  struct { int left{0}; int top{0}; } m_crop;
  float SubtitleDepth(const COverlay& o) const;
  KODI::SUBTITLES::LIFT::CLift m_lift;
  bool m_covered{false};
'''
    yield part(header, '    struct SRenderItem\n', '    float SubtitleDepth(')
    yield part(header, '    void SetSubtitleBars(', '    void SetVideoRect(')
    yield part(header, '    KODI::SUBTITLES::Align m_subtitleAlign', '    KODI::CONTAINER_CROP::Crop m_crop;')
    yield part(header, '    bool m_barsOn{', '    std::optional<double> BarsTextPosition(')
    yield '};\n}\nusing namespace OVERLAY;\n'
    for signature in ('std::vector<CRenderer::SRenderItem> CRenderer::ResolveRenderItems(',
                      'void CRenderer::LiftSubtitles(', 'void CRenderer::GetRenderState(', 'float CRenderer::SubtitleDepth(',
                      'void CRenderer::NoteBitmapContentHeight(', 'bool CRenderer::IsLineOfText(',
                      'CRect CRenderer::GetContentRect(', 'void CRenderer::RepositionBitmapSubtitles(',
                      'bool CRenderer::BarsApply(', 'SUBTITLES::BARS::Place CRenderer::BarsPlaceTop(',
                      'SUBTITLES::BARS::Place CRenderer::BarsPlace('):
        yield function(cpp, signature)


if __name__ == '__main__':
    src = ''.join(fixture(Path(sys.argv[1]) / 'xbmc'))
    (Path(sys.argv[2]) / 'bitmap_fixture.h').write_text(src)
