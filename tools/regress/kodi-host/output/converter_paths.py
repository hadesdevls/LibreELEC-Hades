# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Give the connector tests Kodi's actual capability queries, without opening a DRM device."""
from pathlib import Path
import sys


def section(source, first, after):
    if source.count(first) != 1 or source.count(after) != 1:
        raise SystemExit(f"Expected one section from {first!r} to {after!r}")
    start = source.index(first)
    return source[start:source.index(after, start)]


def main(drm):
    header = (drm / "OutputHandover.h").read_text(encoding="utf-8")
    source = (drm / "OutputHandover.cpp").read_text(encoding="utf-8")
    print(section(header, "class COutputHandover\n", "  //! The HDMI_VIC of a mode"))
    print("};")
    print("namespace {")
    print(section(source, "std::atomic<int> g_converterUse", "// ---- what the drivers call"))
    print(section(source, "constexpr const char* NVIDIA_NEEDS[]", "// Dolby VSIF payload:"))
    print(section(source, "CDetectedProperty& ConverterKept()", "bool AnySet("))
    print("}")
    print(section(source, "void COutputHandover::SetConverterUse(", "void COutputHandover::SetStatePath("))
    print(section(source, "void COutputHandover::SetStatePath(",
                  "unsigned int COutputHandover::Hdmi14bVic(").split("\n}\n", 1)[1])


if __name__ == "__main__":
    main(Path(sys.argv[1]))
