#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The texts of the end of a scan of the video library: in the core and in every language of Estuary that has those of
Hades, with the places of the numbers and the names of the English one, as a text without them would stop the scan.

usage: scan_texts.py <tree>"""

from pathlib import Path
import re
import sys

TREE = Path(sys.argv[1])
TEXTS = {54250: 24190, 54251: 24191, 54252: 62252}
failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print('FAIL: ' + what)


def read(path):
    text = path.read_text(encoding='utf-8')
    found = re.findall(r'^msgctxt "#(\d+)"\nmsgid "(.*)"\nmsgstr "(.*)"$', text, re.M)
    return {int(i): (en, tr) for i, en, tr in found}, [int(i) for i, _, _ in found]


def places(text):
    return sorted(re.findall(r'\{[^}]*\}', text))


core, _ = read(TREE / 'addons/resource.language.en_gb/resources/strings.po')
languages = 0
for path in sorted((TREE / 'addons/skin.estuary/language').glob('*/strings.po')):
    texts, ids = read(path)
    name = path.parent.name.removeprefix('resource.language.')
    if 54245 not in texts:  # (English of other countries, which has no text of Hades)
        continue
    languages += 1
    for estuary, number in TEXTS.items():
        check(ids.count(estuary) == 1, '%s: #%d is there %d times' % (name, estuary, ids.count(estuary)))
        en, tr = texts.get(estuary, ('', ''))
        check(en == core[number][0], '%s: the English of #%d is not that of #%d' % (name, estuary, number))
        if name != 'en_gb':
            check(tr and tr != en, '%s: #%d has no translation' % (name, estuary))
            check(places(tr) == places(en), '%s: #%d has the places %s' % (name, estuary, places(tr)))
check(languages == 72, '%d languages, not 72' % languages)
source = (TREE / 'xbmc/video/VideoInfoScanner.cpp').read_text(encoding='utf-8')
for estuary, number in TEXTS.items():
    check('GetHadesString(%d, %d)' % (number, estuary) in source, '#%d is not used' % estuary)
print('SCANTEXTS PASSED' if not failed else 'SCANTEXTS FAILED (%d)' % failed)
sys.exit(failed != 0)
