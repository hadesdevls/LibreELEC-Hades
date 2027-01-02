#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# What changes when the languages of Kodi in the image go to a newer commit of Kodi's repository, before package.mk does.
#
#   update.py <archive of package.mk> <archive of the newer commit> <the tree of Kodi> [--write]
#
# The archives are https://github.com/xbmc/repo-resources/archive/<commit>.tar.gz. Nothing of them is run or unpacked to
# the disk: both are read in memory, and the newer one goes through the same checks as in the build (languages.py).
#
# Those add-ons follow the English of the newest Kodi. Where it has changed a text that the Kodi of the image still has,
# the newer add-on has no translation for it and the text would turn English. So that is looked for too: with --write,
# the translation that the older add-on had goes into system/language-overlay of the tree of Kodi, which Kodi reads for
# what an add-on leaves untranslated.
import hashlib
import io
import os
import re
import sys
import tarfile
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import languages  # noqa: E402

PREFIX = 'resource.language.'


def read(archive):
    '''The files of an archive by their paths under its one folder, and its commit.'''
    data, top, out = open(archive, 'rb').read(), None, {}
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for member in tar:
            parts = member.name.split('/')
            top = top or parts[0]
            if parts[0] != top or '..' in parts or member.name.startswith('/') or not (member.isdir() or member.isfile()):
                raise languages.Wrong(f'{archive} has {member.name!r}')
            if member.isfile():
                out['/'.join(parts[1:])] = tar.extractfile(member).read()
    return top.rpartition('-')[2], hashlib.sha256(data).hexdigest(), out


def texts(data):
    '''{number: (the English, the translation)}, each as it is in the file.'''
    out = {}
    for block in re.split(r'\n(?:[ \t]*\n)+', data.decode('utf-8-sig').replace('\r\n', '\n')):
        entry = languages.ENTRY.fullmatch(block.strip('\n'))
        if entry:
            english, said = (''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', entry[i])) for i in (2, 3))
            out[int(re.match(r'msgctxt "#(\d+)"', entry[1])[1])] = (english, said)
    return out


def check(files):
    '''The checks of the build, on what would be unpacked. Returns what it says.'''
    names = {p.split('/')[0] for p in files if p.startswith(PREFIX)}
    with tempfile.TemporaryDirectory() as temporary:
        for path, data in files.items():
            if path.startswith(PREFIX):
                path = os.path.join(temporary, 'in', path)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, 'wb') as f:
                    f.write(data)
        languages.main(os.path.join(temporary, 'in'), os.path.join(temporary, 'out'), len(names))
    return sorted(names)


def put(path, missing):
    '''Puts those entries where their numbers go in a file of system/language-overlay.'''
    blocks = open(path, encoding='utf-8').read().rstrip('\n').split('\n\n')
    for number, (english, said) in missing.items():
        at = next((i for i, b in enumerate(blocks) if (m := re.search(r'^msgctxt "#(\d+)"', b, re.M)) and int(m[1]) > number), len(blocks))
        blocks.insert(at, f'msgctxt "#{number}"\nmsgid "{english}"\nmsgstr "{said}"')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n\n'.join(blocks) + '\n')


def main(before, after, kodi, write):
    _, _, old = read(before)
    commit, digest, new = read(after)
    names = check(new)
    was = {p.split('/')[0] for p in old if p.startswith(PREFIX)}
    print(f'\ncame: {sorted(set(names) - was) or "none"}; gone: {sorted(was - set(names)) or "none"}')
    english = texts(open(os.path.join(kodi, 'addons/resource.language.en_gb/resources/strings.po'), 'rb').read())
    overlay = os.path.join(kodi, 'system/language-overlay')
    wrong, lost_of = 0, {}
    for name in names:
        have = texts(new[f'{name}/resources/strings.po'])
        had = texts(old.get(f'{name}/resources/strings.po', b''))
        said = lambda of: {n for n, (e, t) in of.items() if t and n in english and english[n][0] == e}
        file = os.path.join(overlay, name, 'strings.po')
        ours = said(texts(open(file, 'rb').read())) if os.path.exists(file) else set()
        now = said(have)
        lost = {n: had[n] for n in sorted(said(had) - now - ours)}
        version = lambda of: re.search(rb'<addon[^>]*\bversion="([^"]*)"', of.get(f'{name}/addon.xml', b''), re.S)
        v = [m[1].decode() if (m := version(of)) else 'none' for of in (old, new)]
        line = f'{name[len(PREFIX):]:12} {v[0]:>9} -> {v[1]:9} {len(now):5} of {len(english)} texts, {len(now | ours):5} with the overlay'
        if lost and os.path.exists(file):
            lost_of[file] = lost
            line += f'; {"kept in the overlay" if write else "WOULD TURN ENGLISH"}: {len(lost)} ({", ".join("#%d" % n for n in lost)})'
            wrong += not write
        if f'{name}/resources/langinfo.xml' not in new and not os.path.exists(os.path.join(overlay, name, 'langinfo.xml')):
            line += '; IT HAS NO langinfo.xml: Kodi could not load it (system/language-overlay/README.txt)'
            wrong += 1
        print(line)
    if write:
        for file, lost in lost_of.items():
            put(file, lost)
    print(f'\nPKG_VERSION="{commit}"\nPKG_SHA256="{digest}"\nlanguages: {len(names)}')
    return 1 if wrong else 0


if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if a != '--write']
    if len(args) != 3:
        sys.exit(__doc__ or 'usage: update.py <archive of package.mk> <archive of the newer commit> <the tree of Kodi> [--write]')
    try:
        sys.exit(main(*args, '--write' in sys.argv))
    except languages.Wrong as e:
        sys.exit(f'update.py: {e}')
