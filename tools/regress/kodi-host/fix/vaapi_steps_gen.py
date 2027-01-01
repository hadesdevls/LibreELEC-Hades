#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# vaapi_steps_gen.py <kodi tree> <folder>: vaapi_steps.inc, the thread that prepares VAAPI's pictures (its loop and its
# steps) and what the decoder asks it, as VAAPI.cpp and VAAPI.h have them, for vaapi_steps_test.cpp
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


(out / "vaapi_messages.inc").write_text(
    take(header, "class CVaapiBufferStats\n{", "\n};\n") +
    take(header, "class COutputControlProtocol : public Protocol\n{", "\n};\n") +
    take(header, "class COutputDataProtocol : public Protocol\n{", "\n};\n") +
    take(header, "enum class TailResult\n{", "\n};\n"))
(out / "vaapi_steps.inc").write_text(
    take(source, "constexpr unsigned int MISSING_PICTURES_LIMIT =", ";\n") +
    take(source, "enum OUTPUT_STATES\n{", "\n};\n") +
    take(source, "int VAAPI_OUTPUT_parentStates[] = {", "\n};\n") +
    "\n".join(take(source, name) for name in (
        "void COutput::StateMachine(", "void COutput::Process(", "bool COutput::HasWork(", "bool COutput::PreferPP(",
        "CDVDVideoCodec::VCReturn CDecoder::Decode(")))
