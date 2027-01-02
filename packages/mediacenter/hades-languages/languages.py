#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The languages of Kodi for the image, from the add-ons that Kodi publishes (package.mk).
#
#   languages.py <the unpacked repository> <where they go> <how many there must be>
#
# They are texts, and nothing else may come with them: each folder has the four files of a language add-on and no other,
# its addon.xml says that it is that language, needs nothing but Kodi and has no code, and its strings.po is made of whole
# entries. Anything else ends the build, so that a change upstream is looked at by somebody.
#
# What Kodi never reads is left out, which halves what they take in the image: the comments of the translators' tool and
# the entries without a translation (Kodi takes the English text for them, or the one of system/language-overlay). Every
# translation stays as it is, byte for byte, with the English it was made from.
import os
import re
import sys
import xml.etree.ElementTree as ET

FOLDER = re.compile(r'resource\.language\.[a-z]{2,3}(_[a-z]{2})?(@latin)?')
MUST, MAY = {'addon.xml', 'icon.png', 'resources/strings.po'}, {'resources/langinfo.xml'}
POINTS = {'kodi.resource.language', 'kodi.addon.metadata'}
LINES = r'("(?:[^"\\]|\\.)*"(?:\n"(?:[^"\\]|\\.)*")*)'
ENTRY = re.compile(r'(?:#[^\n]*\n)*(msgctxt "#\d+"\nmsgid ' + LINES + r'\nmsgstr ' + LINES + r')\n*')
HEADER = re.compile(r'(?:#[^\n]*\n)*(msgid ""\nmsgstr ' + LINES + r')\n*')


class Wrong(Exception):
    pass


def files_of(folder):
    found = {}
    for where, folders, names in os.walk(folder):
        for name in folders + names:
            path = os.path.join(where, name)
            if os.path.islink(path) or not (os.path.isdir(path) or os.path.isfile(path)):
                raise Wrong(f'{name} is no plain file')
        for name in names:
            path = os.path.join(where, name)
            found[os.path.relpath(path, folder)] = open(path, 'rb').read()
    return found


def xml(data, root):
    text = data.decode('utf-8-sig')
    if '<!DOCTYPE' in text or '<!ENTITY' in text:
        raise Wrong('an XML file with a document type')
    tree = ET.fromstring(text)
    if tree.tag != root:
        raise Wrong(f'<{tree.tag}> where <{root}> goes')
    return tree


def addon(data, name):
    '''Checks that addon.xml is that of this language and of nothing that runs. Returns its version.'''
    tree = xml(data, 'addon')
    version = tree.get('version') or ''
    points = [e.get('point') for e in tree.iter('extension')]
    needs = [e.get('addon') for e in tree.iter('import')]
    if tree.get('id') != name or not re.fullmatch(r'\d+(\.\d+){1,3}', version):
        raise Wrong(f'addon.xml is of {tree.get("id")} {version}')
    if sorted(points) != sorted(POINTS) or needs != ['kodi.resource'] or any(e.get('library') for e in tree.iter()):
        raise Wrong(f'addon.xml has {points} and needs {needs}')
    locale = [e.get('locale') for e in tree.iter('extension') if e.get('point') == 'kodi.resource.language'][0] or ''
    if locale.lower() != name.split('.')[2]:
        raise Wrong(f'addon.xml has the locale {locale}')
    return version


def strings(data):
    '''strings.po with what Kodi reads of it, and how many translations it has.'''
    text = data.decode('utf-8-sig').replace('\r\n', '\n')
    # (Kodi takes what there is between two empty lines as an entry)
    blocks = [b.strip('\n') for b in re.split(r'\n(?:[ \t]*\n)+', text) if b.strip()]
    head = HEADER.fullmatch(blocks[0]) if blocks else None
    if not head or 'charset=utf-8' not in head[2].lower():
        raise Wrong('strings.po has no header, or is in another charset')
    kept, seen = [head[1]], set()
    for block in blocks[1:]:
        if all(line.startswith('#') for line in block.split('\n')):
            continue
        entry = ENTRY.fullmatch(block)
        if not entry:
            raise Wrong(f'strings.po has an entry that cannot be read: {block[:200]!r}')
        number = re.match(r'msgctxt "#(\d+)"', entry[1])[1]
        if number in seen:
            raise Wrong(f'strings.po has #{number} twice')
        seen.add(number)
        if re.sub(r'[\n"]', '', entry[3]):
            kept.append(entry[1])
    return ('\n\n'.join(kept) + '\n').encode(), len(kept) - 1


def main(source, target, expected):
    names = sorted(n for n in os.listdir(source) if n.startswith('resource.'))
    if len(names) != expected:
        raise Wrong(f'{len(names)} languages, and there should be {expected}')
    before = after = 0
    for name in names:
        try:
            if not FOLDER.fullmatch(name):
                raise Wrong('no name of a language')
            files = files_of(os.path.join(source, name))
            if not MUST <= set(files) or set(files) - MUST - MAY:
                raise Wrong(f'its files are {sorted(files)}')
            if not files['icon.png'].startswith(b'\x89PNG\r\n\x1a\n'):
                raise Wrong('icon.png is no PNG')
            version = addon(files['addon.xml'], name)
            if 'resources/langinfo.xml' in files:
                xml(files['resources/langinfo.xml'], 'language')
            before += len(files['resources/strings.po'])
            files['resources/strings.po'], count = strings(files['resources/strings.po'])
            after += len(files['resources/strings.po'])
        except (Wrong, ET.ParseError, UnicodeDecodeError) as e:
            raise Wrong(f'{name}: {e}')
        for path, data in files.items():
            path = os.path.join(target, name, path)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f:
                f.write(data)
            os.chmod(path, 0o644)
        print(f'{name} {version}: {count} texts')
    print(f'{len(names)} languages: {before} bytes of texts, {after} in the image')


if __name__ == '__main__':
    try:
        main(sys.argv[1], sys.argv[2], int(sys.argv[3]))
    except Wrong as e:
        sys.exit(f'languages.py: {e}')
