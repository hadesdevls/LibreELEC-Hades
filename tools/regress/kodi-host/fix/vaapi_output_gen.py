#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Compile the output and return paths of this Kodi tree against a small surface pool.
# The host tests have FFmpeg but no VA driver. The driver calls are exercised separately.
import sys
from pathlib import Path

tree, out = map(Path, sys.argv[1:])
video = tree / "xbmc/cores/VideoPlayer/DVDCodecs/Video"
source = (video / "VAAPI.cpp").read_text()
header = (video / "VAAPI.h").read_text()


def take(text, start, end="\n}\n"):
    if text.count(start) != 1:
        raise ValueError(f"Expected exactly one {start}")
    first = text.index(start)
    return text[first:text.index(end, first) + len(end)]


(out / "vaapi_picture.inc").write_text(
    take(header, "struct SurfaceSyncErrors\n{", "\n};\n") +
    take(header, "struct CVaapiProcessedPicture\n{", "\n};\n"))
methods = [
    "bool CSkipPostproc::Filter(",
    "bool CVppPostproc::PreInit(",
    "bool CVppPostproc::OpenFallback(",
    "bool CVppPostproc::Init(",
    "CVaapiRenderPicture* COutput::ProcessPicture(",
    "void COutput::ReleaseProcessedPicture(",
    "void COutput::ProcessReturnPicture(",
    "void COutput::ProcessReturnProcPicture(",
]
# Only the handoff after vaEndPicture and buffer cleanup is driver independent.
filter_method = take(source, "bool CVppPostproc::Filter(")
handoff = take(filter_method, "  outPic.videoSurface = m_videoSurfaces.GetFree(surf);")
(out / "vaapi_output.inc").write_text(
    "\n".join(take(source, name) for name in methods) +
    "\nbool CVppPostproc::Handoff(CVaapiProcessedPicture& outPic, unsigned surf)\n{\n" +
    handoff)
