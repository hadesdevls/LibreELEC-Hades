# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Every text of the settings add-on of LibreELEC is in the Spanish of Spain, Argentina and Mexico, over the English of today:
# Kodi shows a translation only where its msgid is that English, and the English where there is none.
#   settings_spanish_test.py <sources of the add-on>
import re
import sys
from pathlib import Path

S = r'((?:"(?:[^"\\]|\\.)*"\n?)+)'  # (in one line or in several)


def read(lang):
    text = (Path(sys.argv[1]) / f'resources/language/resource.language.{lang}/strings.po').read_text(encoding='utf-8')
    ids = re.findall(r'^msgctxt "#(\d+)"$', text, re.M)
    # (as Kodi reads them: up to an empty line, and what is after the first msgctxt of a piece is lost)
    found = {int(i): tuple(''.join(line[1:-1] for line in s.splitlines()) for s in (en, tr)) for piece in text.split('\n\n')
             for i, en, tr in re.findall(rf'^msgctxt "#(\d+)"\nmsgid {S}msgstr {S}$', piece.strip('\n'), re.M)[:1]}
    return ids, found


ids, english = read('en_gb')
failed = len(ids) != len(english)
print(f'{"FAIL" if failed else "ok"}: en_gb: {len(ids)} texts, {len(english)} read')
for lang in ('es_es', 'es_ar', 'es_mx'):
    ids, spanish = read(lang)
    none = [n for n, (en, _) in sorted(english.items()) if en and not spanish.get(n, ('', ''))[1]]
    other = [n for n, (en, _) in sorted(spanish.items()) if n in english and en != english[n][0]]
    bad = len(ids) != len(spanish) or none or other
    failed += bool(bad)
    print(f'{"FAIL" if bad else "ok"}: {lang}: {len(ids)} texts, {len(spanish)} read, without Spanish {none[:12]}, of another English {other[:12]}')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(bool(failed))
