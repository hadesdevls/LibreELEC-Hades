#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""imagecache_mutants.py: the mutants of the read ahead of libbluray's image cache (src/libbluray/disc/udf_fs.c with
every patch of the recipe), each a rule changed, which imagecache_test.c must catch with that many failed checks (its
lines that start with FAIL, the FAILED of its last line included).

usage: imagecache_mutants.py list                 one line per mutant: <name> <expected>
       imagecache_mutants.py apply <name> <file>  the mutant's edits made to <file> (status 3 when an edit no longer
                                                  applies: its text is not in the file exactly once)
"""
import sys

MUTANTS = [
    # a new stream reads ahead at once as far as it may: no single chunk after a seek
    ('new-stream-reads-wide', 8, [('    uint32_t window = 1, n;\n', '    uint32_t window = si->ahead_max, n;\n')]),
    # as far ahead whatever is kept: the windows of four streams no longer fit in a small cache
    ('ahead-not-an-eighth', 3, [('                si->ahead_max = si->nchunks / (2 * SI_STREAMS);\n',
                                 '                si->ahead_max = SI_AHEAD_MAX;\n')]),
    # the last chunk of a read ahead kept as whole where it was read in part
    ('part-of-a-chunk-kept-whole', 2, [('n < window && (n + 1) * SI_CHUNK_BLOCKS <= got;',
                                        'n < window && n * SI_CHUNK_BLOCKS < got;')]),
    # a read ahead goes on over a chunk already kept
    ('kept-chunk-read-again', 2, [(' ||\n            _si_kept(si, first + n * SI_CHUNK_BLOCKS)) {\n', ') {\n')]),
    # a read ahead whose first chunk is not read whole is not completed as a read of that chunk alone
    ('no-single-chunk-after-a-failed-read-ahead', 2,
     [('        if (got < SI_CHUNK_BLOCKS) {\n'
       '            /* its first chunk not read whole: completed as a read of that chunk alone */\n'
       '            _si_fill(si, si->ahead, first, SI_CHUNK_BLOCKS, &got);\n'
       '            grown = 1;\n'
       '        }\n', '')]),
    # a stream that finds the next chunk kept is lost
    ('kept-chunk-ends-the-stream', 2, [('                _si_follow(si, &si->streams[ii], first + SI_CHUNK_BLOCKS);\n',
                                        '')]),
    # two streams at the same place both followed
    ('same-place-two-streams', 2,
     [('        if (&si->streams[ii] != s && si->streams[ii].window && si->streams[ii].next == next) {\n',
       '        if (0) {\n')]),
    # a stream held at a chunk of which nothing can be read
    ('stream-held-where-nothing-is-read', 2, [('        if (going_on) {\n            s->window = 0;\n', '        if (0) {\n'
                                               '            s->window = 0;\n')]),
    # one stream followed at a time
    ('one-stream', 6, [('#define SI_STREAMS       4', '#define SI_STREAMS       1')]),
]


def main():
    if len(sys.argv) == 2 and sys.argv[1] == 'list':
        for name, expected, _ in MUTANTS:
            print(name, expected)
        return
    if len(sys.argv) == 4 and sys.argv[1] == 'apply':
        pairs = [m[2] for m in MUTANTS if m[0] == sys.argv[2]]
        if not pairs:
            sys.exit('no mutant %s' % sys.argv[2])
        text = open(sys.argv[3], encoding='utf-8').read()
        for old, new in pairs[0]:
            if text.count(old) != 1:
                print('EDIT NOT APPLIED: the text is there %d times: %r' % (text.count(old), old[:100]))
                sys.exit(3)
            text = text.replace(old, new)
        open(sys.argv[3], 'w', encoding='utf-8').write(text)
        print('mutant %s applied' % sys.argv[2])
        return
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
