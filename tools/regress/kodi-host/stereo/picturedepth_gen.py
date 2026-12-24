#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# takes out of a Kodi tree, as they are written there, what picturedepth_test.cpp compiles and runs:
#   renderer.inc  of CBaseRenderer (BaseRenderer.cpp): GetVideoRect(), SetPictureDepth(), MoveInDepth(), CalcDestRect(),
#                 CalcNormalRenderRect(), ClipRenderRect(), CutTo(), ManageRenderArea(), FilmForShape() and
#                 ZoomToActiveArea()
#   overlay.inc   what the overlay renderer moves a subtitle by for the depth of the picture (OverlayRenderer.cpp)
# Usage: picturedepth_gen.py <tree> <out dir>
import pathlib
import sys

tree, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)


def function(text, head):
    i = text.index(head)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        depth += text[k] == "{"
        depth -= text[k] == "}"
        if depth == 0:
            return text[i:k + 1] + "\n"


renderers = tree / "xbmc/cores/VideoPlayer/VideoRenderers"
base = (renderers / "BaseRenderer.cpp").read_text(encoding="utf-8")
(out / "renderer.inc").write_text("".join(function(base, head) for head in (
    "void CBaseRenderer::GetVideoRect(",
    "void CBaseRenderer::SetPictureDepth(",
    "void CBaseRenderer::MoveInDepth(",
    "void CBaseRenderer::CalcDestRect(",
    "void CBaseRenderer::CalcNormalRenderRect(",
    "void CBaseRenderer::ClipRenderRect(",
    "void CBaseRenderer::CutTo(",
    "void CBaseRenderer::ManageRenderArea(",
    "ACTIVEAREA::Decision CBaseRenderer::FilmForShape(",
    "bool CBaseRenderer::ZoomToActiveArea(",
)), encoding="utf-8")
overlay = (renderers / "OverlayRenderer.cpp").read_text(encoding="utf-8")
(out / "overlay.inc").write_text(function(overlay, "  if (m_pictureDepth != 0.0f)\n"), encoding="utf-8")
