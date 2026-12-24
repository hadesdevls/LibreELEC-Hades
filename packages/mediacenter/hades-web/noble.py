#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The library of the page (page/channel.js asks for ./noble.js), out of the packages of its author.

usage: noble.py <noble-curves> <noble-ciphers> <noble-hashes> <noble.js to write>

Only what the page uses, and what that asks for, in one file: a browser would ask for each of them, one after the other
as it finds their names, and it may have few connections here. The code is its author's, untouched: each file is a
function that gives what the file exports, and its imports are taken from those before it. It stops at anything else
that it does not know: a file that is missing, a package that is not one of the three, an import or an export of
another kind, two files that need each other.
"""
import os
import posixpath
import re
import sys

WANTED = (('curves', 'ed25519.js', 'x25519'), ('ciphers', 'chacha.js', 'chacha20poly1305'),
          ('hashes', 'hmac.js', 'hmac'), ('hashes', 'sha2.js', 'sha256'))
IMPORT = re.compile(r"^import \{([^{}]*)\} from '([^'\n]+)';$", re.M)
EXPORT = re.compile(r'^export (?=(?:async function|function|class|const) (\w+)\b)', re.M)
EXPORTS = re.compile(r'^export \{([^{}]*)\};$', re.M)
OTHER = re.compile(r'^\s*(?:import|export)\b.*|\bimport\s*\(|\brequire\s*\(|\bimport\.meta\b', re.M)
NAME = re.compile(r'\w+(?: as \w+)?')


def stop(text):
    sys.exit('noble.py: ' + text)


def names(text, where, forms=NAME):
    found = [n.strip() for n in text.split(',') if n.strip()]
    for n in found:
        if not forms.fullmatch(n):
            stop('%s has a name that is not known: %s' % (where, n))
    return found


def asked(package, path, name):
    if name.startswith('@noble/'):
        package, _, path = name[len('@noble/'):].partition('/')
        return package, path
    if name.startswith('.'):
        return package, posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
    return stop('%s/%s asks for %s' % (package, path, name))


def variable(package, path):
    return re.sub(r'\W', '_', '%s_%s' % (package, path[:-len('.js')]))


def without_comments(text):
    return re.sub(r'(?m)^\s*//.*$', '', re.sub(r'/\*.*?\*/', '', text, flags=re.S))


def take(folders, package, path, done, above=()):
    where = '@noble/%s/%s' % (package, path)
    if where in done:
        return
    if where in above:
        stop('%s needs itself' % where)
    if package not in folders or path.startswith('..') or not path.endswith('.js'):
        stop('%s is not of the three packages' % where)
    try:
        with open(os.path.join(folders[package], path), encoding='utf-8', newline='') as f:
            text = f.read()
    except FileNotFoundError:
        stop('%s is not there' % where)
    taken = []
    for what, name in IMPORT.findall(text):
        other = asked(package, path, name)
        take(folders, *other, done, (*above, where))
        if names(what, where):
            taken.append('const { %s } = %s;\n' % (', '.join(names(what, where)).replace(' as ', ': '), variable(*other)))
    given = EXPORT.findall(text)
    for what in EXPORTS.findall(text):
        given += names(what, where, re.compile(r'\w+'))
    text = EXPORTS.sub('', EXPORT.sub('', IMPORT.sub('', text)))
    left = OTHER.search(without_comments(text))
    if left:
        stop('%s has an import or an export that is not known: %s' % (where, left[0].strip()))
    done[where] = '// ---- %s\nconst %s = (() => {\n%s%s\nreturn { %s };\n})();\n' % (
        where, variable(package, path), ''.join(taken), text.strip('\n'), ', '.join(given))


def main():
    folders, done = dict(zip(('curves', 'ciphers', 'hashes'), sys.argv[1:4])), {}
    for package, path, _ in WANTED:
        take(folders, package, path, done)
    whole = ''.join(['// The noble libraries, (c) Paul Miller (paulmillr.com), MIT: what the page takes from them (noble.py)\n',
                     *done.values(),
                     *('export const { %s } = %s;\n' % (what, variable(package, path)) for package, path, what in WANTED)])
    with open(sys.argv[4], 'w', encoding='utf-8', newline='') as f:
        f.write(whole)
    print('noble.py: %d files, %d bytes' % (len(done), len(whole.encode())))


if __name__ == '__main__':
    main()
