# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Who may ask for the versions and the extras of a movie, taken from the source; and where Estuary offers them."""
import re
import sys
from pathlib import Path


def piece(source, start, end="\n}\n"):
    assert source.count(start) == 1, start
    a = source.index(start)
    return source[a : source.index(end, a) + len(end)] + "\n"


def generate(kodi, out):
    dialogs = kodi / "xbmc/video/dialogs"
    manager = (dialogs / "GUIDialogVideoManager.cpp").read_text()
    (out / "assets.inc").write_text(
        piece(manager, "bool CGUIDialogVideoManager::IsManageable(")
        + piece(manager, "void CGUIDialogVideoManager::SetSelectedVideoAsset(")
        + piece((dialogs / "GUIDialogVideoManagerVersions.cpp").read_text(),
                "bool CGUIDialogVideoManagerVersions::ManageVideoVersions(")
        + piece((dialogs / "GUIDialogVideoManagerExtras.cpp").read_text(),
                "bool CGUIDialogVideoManagerExtras::ManageVideoExtras("))


def skin(xml):
    """the buttons of the versions and the extras are only of a movie of the library"""
    found = re.findall(r"<onclick>SendClick\((1[45])\)</onclick>\s*<visible>([^<]*)</visible>", Path(xml).read_text())
    bad = [n for n, when in found if "!String.IsEmpty(ListItem.DBID)" not in when]
    print(f"{'FAIL' if bad or sorted(n for n, _ in found) != ['14', '15'] else 'ok'}: {xml}: {found}")
    return not bad and len(found) == 2


if __name__ == "__main__":
    if sys.argv[1] == "--skin":
        sys.exit(0 if all([skin(xml) for xml in sys.argv[2:]]) else 1)
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
