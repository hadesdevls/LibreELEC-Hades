#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""pausedseek_skin.py <Kodi tree> <folder with VideoOSD.xml and Includes_HadesPlayback.xml of the Hades skin>

The rewind and forward buttons of the video controls of both skins do that also in a pause, and are named so.
"""
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

failed = 0
for name, file in (('Estuary', Path(sys.argv[1]) / 'addons/skin.estuary/xml/VideoOSD.xml'),
                   ('Hades', Path(sys.argv[2]) / 'VideoOSD.xml')):
    buttons = {c.get('id'): c for c in ET.parse(file).iter('control')}
    for button, action in (('601', 'PlayerControl(Rewind)'), ('606', 'PlayerControl(Forward)')):
        clicks = [(c.get('condition'), c.text) for c in buttons[button].findall('onclick')]
        if clicks != [(None, action)]:
            failed += 1
            print(f'FAIL: {name}: button {button}: {clicks}')
for v in ET.parse(Path(sys.argv[2]) / 'Includes_HadesPlayback.xml').iter('variable'):
    if v.get('name') in ('HadesRewindLabel', 'HadesForwardLabel') and any('208' in x.text for x in v.findall('value')):
        failed += 1
        print(f'FAIL: Hades: {v.get("name")} says Play')
if not failed:
    print('PAUSEDSEEK-SKIN PASSED')
sys.exit(failed != 0)
