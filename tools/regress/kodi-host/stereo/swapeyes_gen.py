#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# takes out of a Kodi tree, as they are written there, what swapeyes_test.cpp compiles and runs:
#   place.inc    CGraphicContext::StereoCorrection(const CPoint&) (GraphicContext.cpp)
#   view.inc     CGraphicContext::SetStereoView()
#   colours.inc  CRenderSystemGLES::SetStereoMode() (RenderSystemGLES.cpp)
#   swap.inc     CStereoscopicsManager::SwapEyes() (StereoscopicsManager.cpp)
#   layout.inc   the layout that CVideoPlayerVideo::ProcessDecoderOutput() gives a picture (VideoPlayerVideo.cpp)
#   rebuilt.inc, plain.inc  what CDVBridgeGLES::PrepareConversion() and PreparePlain() take for the picture that
#                they hold already (DVBridgeGLES.cpp)
# Usage: swapeyes_gen.py <tree> <out dir>
import pathlib
import sys

tree, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)


def body(text, head):
    i = text.index(head)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        depth += text[k] == "{"
        depth -= text[k] == "}"
        if depth == 0:
            return text[j + 1:k]


def between(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i)]


gfx = (tree / "xbmc/windowing/GraphicContext.cpp").read_text()
(out / "place.inc").write_text(body(gfx, "CPoint CGraphicContext::StereoCorrection(const CPoint &point) const"))
(out / "view.inc").write_text(body(gfx, "void CGraphicContext::SetStereoView(RenderStereoView view)"))
gles = (tree / "xbmc/rendering/gles/RenderSystemGLES.cpp").read_text()
(out / "colours.inc").write_text(
    body(gles, "void CRenderSystemGLES::SetStereoMode(RenderStereoMode mode, RenderStereoView view)"))
manager = (tree / "xbmc/guilib/StereoscopicsManager.cpp").read_text()
(out / "swap.inc").write_text(body(manager, "void CStereoscopicsManager::SwapEyes()"))
video = (tree / "xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp").read_text()
(out / "layout.inc").write_text(
    between(video, "    // set stereo mode if not set by decoder\n", "    // Hades: one eye of a full frame of side by side"))
bridge = (tree / "xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp").read_text()
for name, head in (("rebuilt", "bool CDVBridgeGLES::PrepareConversion(const Layer& base,"),
                   ("plain", "bool CDVBridgeGLES::PreparePlain(const Layer& base,")):
    of = body(bridge, head)
    (out / (name + ".inc")).write_text(between(of, "  const bool again = ", "  m_convertDrawnNow = false;"))
    kept = between(of, "  m_convertSerial = serial;", "  // A failed import")
    (out / (name + "_kept.inc")).write_text(kept)
print("swapeyes: place, view, colours, swap, layout, rebuilt, plain taken out")
