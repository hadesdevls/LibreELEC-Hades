# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Register Hades without changing the choice of skin or requiring its presence."""

import sys
from pathlib import Path
from xml.etree import ElementTree as ET


def register(manifest):
    original = manifest.read_bytes()
    root = ET.fromstring(original)
    if root.tag != "addons" or original.count(b"</addons>") != 1:
        raise ValueError("unexpected Kodi add-on manifest")
    estuary = [node for node in root.findall("addon") if node.text == "skin.estuary"]
    if len(estuary) != 1 or estuary[0].get("optional") == "true":
        raise ValueError("expected one required Estuary skin")
    if any(node.text == "skin.hades" for node in root.findall("addon")):
        raise ValueError("duplicate Hades skin registration")
    entry = b'  <addon optional="true">skin.hades</addon>\n'
    changed = original.replace(b"</addons>", entry + b"</addons>")
    result = ET.fromstring(changed)
    if len(result) != len(root) + 1 or result[-1].text != "skin.hades":
        raise ValueError("could not register the Hades skin")
    manifest.write_bytes(changed)


if __name__ == "__main__":
    register(Path(sys.argv[1]))
