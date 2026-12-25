#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""No list of controls of the Hades look directly inside another that goes the same way. Kodi gives the inner one the
way up and down of the outer one, and its own are lost: from the first button of an empty Movies, up went to the last."""

from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def way(control):
    return (control.findtext('orientation') or 'vertical').strip()


def inner(node, outer=None):
    for child in node:
        now = outer
        if child.tag == 'control':
            now = None
            if child.get('type') == 'grouplist':
                now = child
                if outer is not None and way(outer) == way(child):
                    yield child.get('id')
        yield from inner(child, now)


if __name__ == '__main__':
    skin = Path(sys.argv[2]) if len(sys.argv) > 2 else (
        Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades/overlay/xml')
    files = sorted(skin.glob('*.xml'))
    found = [f'{file.name}: {number}' for file in files for number in inner(ET.parse(file).getroot())]
    print(f'Lists inside a list of the same way: {len(found)}' if files else 'no skin', *found)
