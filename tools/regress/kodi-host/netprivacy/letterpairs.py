#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""letterpairs.py <folder with resource.language.*> <kodi tree> <LibreELEC packages folder> [<check>]: the table of
LogAddress.h (PAIRS) that tells a word from letters at random: how often a letter follows another one.

Two kinds of words: those of the texts of LibreELEC Settings in fourteen languages and of Kodi's in English, each
counted once a language, and the names of the folders, files and packages of the two trees, counted eight times: these
are what the addresses of a log are made of. 5 is as often as if any letter could follow; each step up, twice that, and
each step down, half.

With "check", instead: how many names of the second kind a table made without them (five parts, each read with the table
of the other four) takes for random letters, and how many random ones it takes for words, at the two limits of the log.
"""
import collections
import glob
import math
import os
import random
import re
import sys

LANGUAGES = 'en_gb es_es fr_fr de_de it_it pt_pt nl_nl sv_se da_dk nb_no pl_pl fi_fi ca_es ro_ro'.split()
LETTERS = 'abcdefghijklmnopqrstuvwxyz'


def words(text):
    return {w.lower() for w in re.findall(r'[^\W\d_]+', text) if w.isascii() and len(w) >= 3}


def texts(path, key):
    return ' '.join(re.findall(r'^%s "(.*)"$' % key, open(path, encoding='utf-8').read(), re.M))


def names(folder, files):
    out = set()
    for _, dirs, leaves in os.walk(folder):
        dirs[:] = [d for d in dirs if not d.startswith('.')]
        out.update(dirs)
        if files:
            out.update(leaf.split('.')[0] for leaf in leaves)
    return out


def pieces(some):
    return sorted({p.lower() for n in some for p in re.findall('[A-Za-z]+', n) if len(p) >= 5})


def table(spoken, named):
    count = collections.Counter()
    for some, weight in ((spoken, 1), (named, 8)):
        for w in some:
            for a, b in zip(w, w[1:]):
                count[a + b] += weight
    row = collections.Counter()
    for pair, n in count.items():
        row[pair[0]] += n
    return {a + b: max(0, min(9, round(5 + math.log2((count[a + b] + .3) / (row[a] + .3 * 26) * 26))))
            for a in LETTERS for b in LETTERS}


def read(t, w):
    return sum(t[a + b] for a, b in zip(w, w[1:])) / (len(w) - 1)


def main():
    languages, kodi, packages = sys.argv[1:4]
    spoken = []
    for name in LANGUAGES:
        spoken += words(texts(os.path.join(languages, 'resource.language.%s' % name, 'strings.po'),
                              'msgid' if name == 'en_gb' else 'msgstr'))
    spoken += words(texts(os.path.join(kodi, 'addons/resource.language.en_gb/resources/strings.po'), 'msgid'))
    spoken = sorted(set(spoken))
    parts = {'kodi': pieces(names(os.path.join(kodi, 'xbmc'), True) | names(os.path.join(kodi, 'addons'), True)),
             'packages': pieces(names(packages, False))}
    named = sorted(set(sum(parts.values(), [])))
    if len(sys.argv) < 5:
        t = table(spoken, named)
        for a in LETTERS:
            print('    "%s", // %s' % (''.join(str(t[a + b]) for b in LETTERS), a))
        return
    random.seed(3)
    random.shuffle(named)
    folds = [(table(spoken, [w for i, w in enumerate(named) if i % 5 != k]), set(named[k::5])) for k in range(5)]
    whole = table(spoken, named)
    print('%d words, %d names' % (len(spoken), len(named)))
    for limit in (3.8, 4.2, 4.6, 5.0):
        hidden = {n: '%.1f %%' % (100 * sum(read(next(t for t, s in folds if w in s), w) < limit for w in v) / len(v))
                  for n, v in parts.items()}
        passed = {n: '%.1f %%' % (100 * sum(read(whole, ''.join(random.choices(LETTERS, k=n))) >= limit
                                            for _ in range(20000)) / 20000) for n in (6, 7, 8, 10, 12)}
        print('limit %.1f: names taken for random letters' % limit, hidden, 'random letters taken for a word', passed)


if __name__ == '__main__':
    main()
