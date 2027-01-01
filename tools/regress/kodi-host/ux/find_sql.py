#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""find_sql.py <Kodi source>: what the search of Hades asks the databases of Kodi for: what is on in each channel, and what comes
next (pvr/epg/EpgDatabase.cpp), and the genres with a picture of one of theirs (video/VideoDatabase.cpp); and the date that Continue
watching reads of a film there.

The questions are taken out of the source and asked to SQLite, over tables with the names that Kodi gives them. Each of the changes
listed below must make the same checks fail."""
from pathlib import Path
import re
import sqlite3
import sys

EPG, VIDEO = 'xbmc/pvr/epg/EpgDatabase.cpp', 'xbmc/video/VideoDatabase.cpp'
CHANGES = (
    (EPG, '"CROSS JOIN epgtags ON', '"JOIN epgtags ON'),
    (EPG, 'SELECT MAX(t.iStartTime)', 'SELECT MIN(t.iStartTime)'),
    (EPG, 'SELECT MIN(t.iStartTime)', 'SELECT MAX(t.iStartTime)'),
    (EPG, 't.iStartTime <= %lld), "', 't.iStartTime < %lld), "'),
    (EPG, '"WHERE epgtags.iEndTime > %lld"', '"WHERE epgtags.iEndTime >= %lld"'),
    (EPG, '"WHERE epgtags.iEndTime > %lld"', '"WHERE %lld"'),
    (EPG, 'epgtags.iStartTime > %lld, epgtags.sTitle', 'epgtags.iStartTime >= %lld, epgtags.sTitle'),
    (VIDEO, '"WHERE genre_link.media_type = \'%s\' "\n                            "GROUP BY', '"WHERE \'%s\' = \'%s\' "\n                            "GROUP BY'),
    (VIDEO, '"GROUP BY genre.genre_id, genre.name ORDER BY genre.name"', '"GROUP BY genre.name"'),
    (VIDEO, "art.type = 'fanart' \"\n", "1 \"\n"),
    (VIDEO, '"art.media_type = genre_link.media_type AND ', '"'),
    (VIDEO, '"WHERE genre_link.genre_id = %i AND genre_link.media_type = \'%s\' "', '"WHERE %i AND genre_link.media_type = \'%s\' "'),
    (VIDEO, '"ORDER BY genre_link.media_id DESC LIMIT %i"', '"ORDER BY genre_link.media_id LIMIT %i"'),
    (VIDEO, 'played.IsValid() ? played.GetAsDBDateTime() : std::string{}', 'played.GetAsDBDateTime()'),
)


def question(text, function, given):
    """The SQL of a function, with what it is given in it"""
    body = text[text.index(function):]
    call = body[body.index('PrepareSQL('):]
    parts = re.match(r'PrepareSQL\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)', call)[1]
    sql = ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', parts))
    given = list(given)
    return re.sub(r'%(?:lld|i|s)', lambda _: str(given.pop(0) if given else 'movie'), sql)


NOW = 1800000000
#           the guide, when it begins and ends (from now), and what it is
ON = ((1, -3600, -600, 'Before'), (1, -600, 1200, 'Now'), (1, 1200, 3000, 'Next'), (1, 3000, 9000, 'Later'),
      (2, -3600, -600, 'Ended'), (2, 600, 1200, 'After the gap'),
      (3, -3600, -600, 'All gone'), (4, -60, 600, 'The last one'), (5, 0, 600, 'Just begun'), (5, -600, 0, 'Just ended'),
      (6, -7200, 7200, 'A long one'), (6, -60, 600, 'A short one over it'), (7, -600, 0, 'Ended now'))
GENRES = ((1, 'Terror'), (2, 'Drama'), (3, 'Of nothing'), (4, 'Terror'))
LINKS = ((1, 10, 'movie'), (1, 11, 'movie'), (1, 12, 'movie'), (2, 11, 'movie'), (2, 10, 'tvshow'), (1, 13, 'episode'), (4, 14, 'movie'))
ART = ((10, 'movie', 'fanart'), (11, 'movie', 'fanart'), (12, 'movie', 'poster'), (11, 'tvshow', 'fanart'), (10, 'tvshow', 'poster'), (14, 'movie', 'fanart'))


def look(texts):
    said = []

    def check(good, what):
        if not good:
            said.append(what)
        check.all += 1
    check.all = 0
    db = sqlite3.connect(':memory:')
    db.executescript('CREATE TABLE epg (idEpg integer primary key, sName varchar(64));'
                     'CREATE TABLE epgtags (idBroadcast integer primary key, idEpg integer, sTitle varchar(128), iStartTime integer, iEndTime integer);'
                     'CREATE UNIQUE INDEX idx_epg_idEpg_iStartTime on epgtags(idEpg, iStartTime desc);'
                     'CREATE INDEX idx_epg_iEndTime on epgtags(iEndTime);'
                     'CREATE TABLE genre (genre_id integer primary key, name text);'
                     'CREATE TABLE genre_link (genre_id integer, media_id integer, media_type text);'
                     'CREATE TABLE art (art_id integer primary key, media_id integer, media_type text, type text, url text)')
    db.executemany('INSERT INTO epg VALUES (?, ?)', [(i, 'Guide') for i in range(1, 9)])
    db.executemany('INSERT INTO epgtags (idEpg, iStartTime, iEndTime, sTitle) VALUES (?, ?, ?, ?)',
                   [(epg, NOW + start, NOW + end, title) for epg, start, end, title in ON])
    db.executemany('INSERT INTO genre VALUES (?, ?)', GENRES)
    db.executemany('INSERT INTO genre_link VALUES (?, ?, ?)', LINKS)
    db.executemany('INSERT INTO art (media_id, media_type, type) VALUES (?, ?, ?)', ART)

    titles = question(texts[EPG], 'CPVREpgDatabase::GetTitles', [NOW] * 4)
    got = {(epg, next_): title for epg, next_, title in db.execute(titles)}
    expected = {(1, 0): 'Now', (1, 1): 'Next', (2, 1): 'After the gap', (4, 0): 'The last one', (5, 0): 'Just begun', (6, 0): 'A short one over it'}
    for of in sorted({*got, *expected}):
        check(got.get(of) == expected.get(of), f'on: guide {of[0]}, {"next" if of[1] else "now"}: {got.get(of)!r}, not {expected.get(of)!r}')
    plan = [row[3] for row in db.execute('EXPLAIN QUERY PLAN ' + titles)]
    check(plan[0].startswith('SCAN epg') and 'idx_epg_idEpg_iStartTime (idEpg=? AND iStartTime=?)' in plan[1],
          f'on: it goes guide by guide, whatever each has: {plan[:2]}')

    def genres(kind):
        return list(db.execute(question(texts[VIDEO], 'CVideoDatabase::GetGenresOf(const', [kind])))
    check(genres('movie') == [(2, 'Drama', 1), (1, 'Terror', 3), (4, 'Terror', 1)], f'genres: of the films: {genres("movie")}')
    check(genres('tvshow') == [(2, 'Drama', 1)], f'genres: of the series: {genres("tvshow")}')

    def drawn(genre, kind, most):
        return [row[0] for row in db.execute(question(texts[VIDEO], 'CVideoDatabase::GetArtOfGenre(', [genre, kind, most]))]
    check(drawn(1, 'movie', 1) == [11], f'genres: the newest that has a picture: {drawn(1, "movie", 1)}')
    check(drawn(1, 'movie', 9) == [11, 10], f'genres: and the others: {drawn(1, "movie", 9)}')
    check(drawn(2, 'tvshow', 9) == [], f'genres: a film is not a series: {drawn(2, "tvshow", 9)}')

    # A date that is not there reads as 1601-01-01, an old one: what another program left begun without it would go behind "More..."
    begun = texts[VIDEO][texts[VIDEO].index('CVideoDatabase::GetContinueWatching('):]
    begun = begun[begun.index('for (const auto& film : films)'):begun.index('"Continue.Touched"')]
    check(re.search(r'const CDateTime& played = film->GetVideoInfoTag\(\)->m_lastPlayed;\s*'
                    r'const std::string when = played\.IsValid\(\) \? played\.GetAsDBDateTime\(\) : std::string\{\};', begun) is not None,
          'begun: a film without a date is given one')
    return said, check.all


if __name__ == '__main__':
    tree = Path(sys.argv[1])
    texts = {name: (tree / name).read_text() for name in (EPG, VIDEO)}
    failed, total = look(texts)
    print('\n'.join(failed + [f'Questions to the databases failures: {len(failed)}/{total}']))
    caught = 0
    for name, old, new in CHANGES:
        if texts[name].count(old) != 1:
            raise ValueError(f'{name}: expected once: {old!r}')
        if look({**texts, name: texts[name].replace(old, new)})[0]:
            caught += 1
        else:
            print('Not caught:', name, old, file=sys.stderr)
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(bool(failed) or caught != len(CHANGES))
