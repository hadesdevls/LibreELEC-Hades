#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A music folder that is scanned again: each song keeps its history and none is lost to another one's id.

rescan.py <kodi tree>: builds Kodi's own steps with rescan.cpp and runs their SQL on a library in memory.
"""
import re
import sqlite3
import subprocess
import sys
import tempfile
from itertools import permutations
from pathlib import Path

COLUMNS = 'idSong, strFileName, iTrack, iTimesPlayed, rating, userrating, dateNew, lastplayed'


def one(pattern, text, what):
    found = re.findall(pattern, text, re.M | re.S)
    if len(found) != 1:
        raise ValueError('%d definitions of %s' % (len(found), what))
    return found[0]


def build(tree, work):
    music = tree / 'xbmc/music'
    scanner = (music / 'infoscanner/MusicInfoScanner.cpp').read_text()
    database, header = (music / 'MusicDatabase.cpp').read_text(), (music / 'MusicDatabase.h').read_text()
    (work / 'scanner.inc').write_text(one(
        r'^static bool SortSongsByTrack\(.*?(?=^CInfoScanner::InfoRet CMusicInfoScanner::UpdateAlbumInfo)',
        scanner, 'FileItemsToAlbums'))
    (work / 'members.inc').write_text(''.join(re.findall(r'^  int m_reservedSongId[^\n]*\n', header, re.M)))
    (work / 'database.inc').write_text('\n\n'.join(
        one(r'^[a-z]+ CMusicDatabase::' + n + r'\(.*?^}', database, n) for n in ('EmptyCache', 'RemoveSongsFromPath')))
    (work / 'insert.inc').write_text(one(
        r'^      strSQL = "INSERT INTO song \(".*?(?=^    }\n    else)', database, 'the insertion of a song'))
    table = one(r'"(CREATE TABLE song \(.*?)\);', database, 'the table').replace('"', '')
    trigger = one(r'"(CREATE TRIGGER tgrInsertSong AFTER.*?)\);', database, 'the trigger').replace('"', '')
    exe = work / 'rescan'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I', work, Path(__file__).resolve().with_name('rescan.cpp'),
                    '-o', exe], check=True, timeout=120)
    return exe, table, trigger


class Library:
    """The songs before, by folder: (id, file, track). Each one was played, and rated, as many times as its id."""

    def __init__(self, table, trigger, songs, mysql=False):
        self.db = sqlite3.connect(':memory:', isolation_level=None)
        self.mysql, self.top = mysql, max((s[0] for s in songs), default=0)
        self.db.execute(table)
        self.db.execute(trigger)
        self.db.execute('CREATE TABLE path (strPath text)')
        self.db.execute("CREATE VIEW songview AS SELECT *, substr(strFileName, 1, instr(strFileName, '/')) AS strPath "
                        'FROM song')
        for i, file, track in songs:
            self.db.execute('INSERT INTO song (%s) VALUES (?, ?, ?, ?, ?, ?, ?, ?)' % COLUMNS,
                            (i, file, track, i, i % 10, i % 10, 'added%d' % i, 'played%d' % i))

    def answer(self, sql):
        if sql.startswith('SELECT * FROM songview'):
            rows = self.db.execute(sql.replace('*', COLUMNS)).fetchall()
            return '\n'.join([str(len(rows))] + [' '.join(map(str, r)) for r in rows])
        if self.mysql and sql.startswith('INSERT'):
            if 'FROM song' in sql:  # MySQL does not read the table that it writes to
                return 'error'
            # its counter never goes back to an id that was used
            sql = sql.replace('VALUES (NULL', 'VALUES (%d' % (self.top + 1))
        try:
            i = self.db.execute(sql).lastrowid
        except sqlite3.IntegrityError:
            return 'error'
        self.top = max(self.top, i)
        return str(i)

    def scan(self, exe, *folders):
        """folders: (folder, [(file, track, album, MusicBrainz id)]), or 'commit'"""
        args = []
        for f in folders:
            args += ['commit'] if f == 'commit' else [f[0]] + [str(v) for item in f[1] for v in item] + ['--']
        with subprocess.Popen([exe, '0' if self.mysql else '1'] + args, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as p:
            for sql in p.stdout:
                p.stdin.write(self.answer(sql.rstrip('\n')) + '\n')
                p.stdin.flush()
        if p.returncode:
            raise ValueError('exit %d' % p.returncode)
        # its file, its track, and the id of the song whose history it has
        return sorted((r[1], r[2], r[3], r[0] == r[3] and r[6] == 'added%d' % r[3] and r[7] == 'played%d' % r[3]
                       if r[3] else r[6][:2] == '20' and r[7] is None)
                      for r in self.db.execute('SELECT %s FROM song' % COLUMNS))


def items(file, tracks, album='Title', mbid='-'):
    return [(file, t, album, mbid) for t in tracks]


def main(tree, work):
    exe, table, trigger = build(tree, work)
    A, B, C, D = 'm/a.flac', 'm/b.flac', 'm/c.flac', 'm/d.flac'
    cases = []
    for tag in ('-', 'mbid'):
        cue = items(A, (1, 2, 3), mbid=tag)
        cases += [
            ('first scan', [], [('m/', cue)], {(A, 1): 0, (A, 2): 0, (A, 3): 0}),
            ('a sheet added to one file', [(11, A, 1)], [('m/', cue)], {(A, 1): 11, (A, 2): 0, (A, 3): 0}),
            ('and another file after it', [(11, A, 1), (12, B, 4)], [('m/', cue + items(B, (4,), mbid=tag))],
             {(A, 1): 11, (A, 2): 0, (A, 3): 0, (B, 4): 12}),
            ('a sheet that stays', [(11, A, 1), (12, A, 2), (13, A, 3)], [('m/', cue)],
             {(A, 1): 11, (A, 2): 12, (A, 3): 13}),
            ('a track added inside a sheet', [(11, A, 1), (12, A, 3)], [('m/', cue)], {(A, 1): 11, (A, 2): 0, (A, 3): 12}),
            ('a file before the last ones', [(11, B, 2), (12, C, 3)],
             [('m/', items(A, (1,), mbid=tag) + items(B, (2,), mbid=tag) + items(C, (3,), mbid=tag))],
             {(A, 1): 0, (B, 2): 11, (C, 3): 12}),
            ('ids in another order than the files', [(13, A, 4), (11, B, 1)],
             [('m/', items(B, (1,), mbid=tag) + items(C, (2,), mbid=tag) + items(D, (3,), mbid=tag) +
               items(A, (4,), mbid=tag))], {(B, 1): 11, (C, 2): 0, (D, 3): 0, (A, 4): 13}),
            ('a track number that changed', [(11, A, 8)], [('m/', items(A, (3,), mbid=tag))], {(A, 3): 11}),
            ('a file that left', [(11, A, 1), (12, B, 2)], [('m/', items(A, (1,), mbid=tag))], {(A, 1): 11}),
            ('every file replaced', [(11, A, 1), (12, B, 2)], [('m/', items(C, (3,), mbid=tag))], {(C, 3): 0}),
            ('an empty folder', [(11, A, 1)], [('m/', [])], {}),
            ('two folders before a commit', [(11, 'l/a', 1), (12, A, 2), (13, B, 3)],
             [('l/', items('l/0', (4,)) + items('l/a', (1,))), ('m/', items('m/0', (5,)) + items(A, (2,)) + items(B, (3,)))],
             {('l/0', 4): 0, ('l/a', 1): 11, ('m/0', 5): 0, (A, 2): 12, (B, 3): 13}),
            ('and after one', [(11, 'l/a', 1), (12, 'l/b', 2), (13, A, 3)],
             [('l/', items('l/0', (4,)) + items('l/a', (1,))), 'commit', ('m/', items('m/0', (5,)) + items(A, (3,)))],
             {('l/0', 4): 0, ('l/a', 1): 11, ('m/0', 5): 0, (A, 3): 13}),
        ]
    named = len(cases)
    # three songs that return and two new ones in every order, with songs of other folders below and above them
    for others in ((), (9,), (12,), (14,), (100000,)):
        ids = [i for i in (10, 11, 13) if i not in others]
        old = [(i, 'm/%d' % i, i) for i in ids]
        for order in permutations(ids + [1, 2]):
            tracks = [t + 1 for t in range(len(order))]
            cases.append(('order %s with %s' % (order, others), old + [(i, 'o/%d' % i, 1) for i in others],
                          [('m/', [('m/%d' % f, t, 'Title', '-') for f, t in zip(order, tracks)])],
                          {('m/%d' % f, t): f if f in ids else 0 for f, t in zip(order, tracks)} |
                          {('o/%d' % i, 1): i for i in others}))
    failures = checks = 0
    for mysql, some in ((False, cases), (True, cases[:named])):
        for name, before, folders, after in some:
            checks += 1
            found = Library(table, trigger, before, mysql).scan(exe, *folders)
            if found != sorted((f, t, i, True) for (f, t), i in after.items()):
                failures += 1
                if failures <= 40:
                    print('FAIL %s%s: %s' % (name, ', MySQL' if mysql else '', found))
    print('Music rescan failures: %d/%d' % (failures, checks))
    return failures != 0


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        sys.exit(main(Path(sys.argv[1]).resolve(), Path(name)))
