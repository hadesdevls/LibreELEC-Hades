#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""content_rating.py <kodi>: the age rating of a film without what says nothing of it (video/ContentRating.h, which is what
ListItem.ContentRating gives), and as it is where that is not clear. Each change listed below has to be seen."""
from pathlib import Path
import subprocess
import sys
import tempfile

KODI = Path(sys.argv[1]) / 'xbmc'
SAID = '''\
Rated PG-13 = PG-13
rated r = r
Rated R for strong bloody violence and language = R
Rated: PG = PG
Rated = 
Rated  = 
Rated Not Rated = Not Rated
US:R = R
us: PG-13 = PG-13
USA:Rated NC-17 = NC-17
US:R / GB:15 / DE:16 = R
GB:12A = 12A
Germany:12 = 12
United Kingdom:18 = 18
United States of America:PG = PG
Netherlands:9 = 9
PG-13 = PG-13
TV-MA = TV-MA
Not Rated = Not Rated
Unrated = Unrated
FSK 16 = FSK 16
FSK:16 = FSK:16
BBFC:15 = BBFC:15
12 = 12
+16 = +16
12/13 = 12/13
Todos los públicos = Todos los públicos
De 7 a 12 años: con aviso = De 7 a 12 años: con aviso
 = '''.split('\n')
CODE = r'''
#include "video/ContentRating.h"
#include <iostream>
int main()
{
  for (std::string line; std::getline(std::cin, line);)
    std::cout << KODI::VIDEO::CONTENTRATING::Clean(line) << '\n';
}
'''
CHANGES = [('Country(Trim(rating.substr(0, colon)))', 'true'), ("rating.substr(0, rating.find('/'))", 'rating'), ('if (at > 0 && Same(', 'if (false && Same('),
           ('same(country.alpha2) || ', ''), ('same(country.alpha3) ||', ''), ('name.substr(0, name.find(" ("))', 'name'),
           ('return std::ranges::any_of(SAID, same) ||', 'return'), ('{}, Small, Small', '{}')]


def run(change, folder):
    text = (KODI / 'video/ContentRating.h').read_text(encoding='utf-8')
    if change:
        assert text.count(change[0]) == 1, change
        text = text.replace(*change)
    (folder / 'video').mkdir(parents=True)
    (folder / 'video/ContentRating.h').write_text(text, encoding='utf-8')
    (folder / 'utils').mkdir()
    (folder / 'utils/StringUtils.h').write_text(  # (what the table of countries asks of it)
        '#pragma once\n#include <string_view>\nstruct StringUtils { static constexpr bool IsAsciiTrimmed(std::string_view) { return true; } };\n')
    subprocess.run(['g++', '-std=c++20', '-O0', '-w', '-I', folder, '-idirafter', KODI, '-x', 'c++', '-', '-o', folder / 't'], input=CODE,
                   text=True, check=True)
    said = subprocess.run([folder / 't'], input=''.join(line.split(' = ')[0] + '\n' for line in SAID), text=True, capture_output=True,
                          check=True, timeout=20).stdout.split('\n')[:-1]
    assert len(said) == len(SAID)
    return [f'"{line}": "{one}"' for line, one in zip(SAID, said) if line.split(' = ', 1)[1] != one]


with tempfile.TemporaryDirectory() as work:
    wrong = run(None, Path(work) / 'whole')
    for line in wrong:
        print('  ' + line)
    missed = [one for n, one in enumerate(CHANGES) if not run(one, Path(work) / str(n))]
    for one in missed:
        print('  not seen:', one)
    label = (KODI / 'guilib/guiinfo/VideoGUIInfo.cpp').read_text(encoding='utf-8')
    asked = 'case LISTITEM_CONTENT_RATING:\n        value = KODI::VIDEO::CONTENTRATING::Clean(tag->m_strMPAARating);' in label and \
            'case LISTITEM_MPAA:\n        value = tag->m_strMPAARating;' in label
    print(f'Ratings said wrong: {len(wrong)}, asked {"as it is" if asked else "no"}')
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(bool(wrong or missed or not asked))
