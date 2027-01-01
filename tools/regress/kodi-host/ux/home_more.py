#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_more.py <Kodi source>: what the page of a title shows of the rest of the library (windows/HomeMore.*).

Its queries are asked to a small library of SQLite, as Kodi has it. Each of the changes listed below must make the same
checks fail."""
from pathlib import Path
import sqlite3
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

RULES, FIND = 'windows/HomeMore.h', 'windows/HomeMore.cpp'
CHANGES = (
    (RULES, 'std::min(found->second, ENOUGH)', 'found->second'),
    (RULES, 'if (count > most && ', 'if (count >= most && '),
    (RULES, ' && names[i] != except', ''),
    (RULES, 'i < names.size() && i < BILLED', 'i < names.size()'),
    (RULES, 'genres + common.ofGenres - common.genres', 'genres'),
    (RULES, 'kind < 0.3 && matter < 0.3', 'kind < 0.3'),
    (RULES, 'if (kind < 0.3 && matter < 0.3)\n    return 0;', ''),
    (RULES, 'std::min(common.people, 3)', 'common.people'),
    (RULES, 'common.tags > 1', 'common.tags > 0'),
    (RULES, 'std::max(0.0, 1 - std::abs(year - common.year) / 25.0)', '0'),
    (RULES, 'year > 0 && common.year > 0 ? ', 'true ? '),
    (RULES, 'found.size() && i < limit', 'found.size()'),
    (RULES, 'std::ranges::greater{}', 'std::ranges::less{}'),
    (RULES, '" UNION SELECT " + who +', '" UNION ALL SELECT " + who +'),
    (RULES, 'WHERE NOT (media_type', 'WHERE (media_type'),
    (RULES, 'episode.idShow, \'tvshow\'', 'episode.idEpisode, \'tvshow\''),
    (RULES, '"\' AND media_id <> "', '"\' AND media_id = "'),
    (RULES, 'HAVING shared > 0', ''),
    (RULES, 'table + (film ? ".idMovie" : ".idShow")', 'table + ".idMovie"'),
    (FIND, 'if (about.type.empty() || VideosLocked() || ', 'if (about.type.empty() || '),
    (FIND, 'IsSame(about, tag) ||\n', '\n'),
    (FIND, 'items->Size() >= static_cast<int>(limit) || ', ''),
    (FIND, '!shown.emplace(tag.m_type, tag.m_iDbId).second', 'false'),
    (FIND, 'tag.m_iDbId == about.id', 'true'),
    (FIND, 'tag.GetYear() == about.year &&', 'true &&'),
    (FIND, 'about.set > 0 ? about.set : database.GetSetByName(about.setName)', 'about.set'),
    (FIND, 'Foremost(about.cast, more.others, director)', 'Foremost(about.cast, more.others)'),
    (FIND, 'if (about.alike)\n', ''),
    (FIND, 'about.alike = !part', 'about.alike = true'),
    (FIND, 'part ? tag.m_iIdShow : tag.m_iDbId', 'tag.m_iDbId'),
    (FIND, 'part || !tag.HasYear() ? 0', '!tag.HasYear() ? 0'),
    (FIND, 'tag.m_type == MediaTypeTvShow || tag.m_type == MediaTypeSeason', 'tag.m_type == MediaTypeTvShow'),
    (FIND, 'if (waiting.expired())', 'if (false)'),
)

# The people: 1 an actor of films 1, 2 and of an episode of series 10 | 2 directs 1 and 3, acts in 3
# and writes two episodes of 10 | 3 is only in 1
LIBRARY = '''
CREATE TABLE actor_link (actor_id, media_id, media_type); CREATE TABLE director_link (actor_id, media_id, media_type);
CREATE TABLE writer_link (actor_id, media_id, media_type); CREATE TABLE genre_link (genre_id, media_id, media_type);
CREATE TABLE tag_link (tag_id, media_id, media_type);
CREATE TABLE movie (idMovie, premiered); CREATE TABLE tvshow (idShow, c05); CREATE TABLE episode (idEpisode, idShow);
INSERT INTO movie VALUES (1, '2001-01-01'), (2, '2005-05-05'), (3, '1990'), (4, '2002-02-02');
INSERT INTO tvshow VALUES (1, '1999-09-09'), (10, '2010-10-10');
INSERT INTO episode VALUES (100, 10), (101, 10);
INSERT INTO actor_link VALUES (1, 1, 'movie'), (1, 2, 'movie'), (1, 100, 'episode'), (1, 101, 'episode'), (2, 3, 'movie'),
  (3, 1, 'movie'), (1, 7, 'musicvideo');
INSERT INTO director_link VALUES (2, 1, 'movie'), (2, 3, 'movie'); INSERT INTO writer_link VALUES (1, 1, 'tvshow'),
  (2, 100, 'episode'), (2, 101, 'episode');
INSERT INTO genre_link VALUES (5, 1, 'movie'), (6, 1, 'movie'), (5, 2, 'movie'), (7, 2, 'movie'), (8, 2, 'movie'),
  (7, 3, 'movie'), (5, 4, 'movie'), (6, 4, 'movie'), (5, 10, 'tvshow'), (6, 1, 'tvshow');
INSERT INTO tag_link VALUES (1, 2, 'movie'), (2, 2, 'movie'), (1, 4, 'movie'), (3, 4, 'movie'), (1, 10, 'tvshow');
'''
ANSWERS = ([(1, 3), (2, 2)], [(2, 1, 3, '2005-05-05'), (4, 2, 2, '2002-02-02')], [(10, 1, 1, '2010-10-10')],
           [(2, 2), (4, 1)])


def queries(check, told=[]):
    # what is wrong is only told of the source as it is, asked first, and not of each change that has to be caught
    tell = print if not told else lambda *_: None
    told.append(check)
    asked = subprocess.run([check, 'queries'], capture_output=True, text=True).stdout.strip().split('\n')
    library = sqlite3.connect(':memory:')
    library.executescript(LIBRARY)
    try:
        got = [sorted(library.execute(query).fetchall()) for query in asked]
    except sqlite3.Error as error:
        tell(f'FAIL: {error}')
        return False
    for query, one, right in zip(asked, got, ANSWERS):
        if one != right:
            tell(f'FAIL: {query}: {one}, and not {right}')
    return got == list(ANSWERS)


run((RULES, FIND), CHANGES, Path(__file__).with_name('home_more_test.cpp'), queries)
