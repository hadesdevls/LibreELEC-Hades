#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The recipe of the languages of Kodi in the image (packages/mediacenter/hades-languages), with a repository of two
# languages made here: what goes into the image, byte for byte; that the build stops at anything that is no text of a
# language; and what update.py says, and keeps, where a newer commit has lost a translation that this Kodi still needs.
#
#   recipe_test.py <folder of the package>
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile

PACKAGE = os.path.abspath(sys.argv[1])
failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(f'{"ok" if ok else "FAIL"}: {what}')


def addon(code, version='11.0.5', point='kodi.resource.language', more='', needs='kodi.resource', own=None, top=''):
    low, _, land = code.partition('_')
    locale = f'{low}_{land.upper()}' if land else low
    return f'''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>{top}
<addon id="{own or 'resource.language.' + code}" version="{version}" name="X" provider-name="Team Kodi">
  <requires><import addon="{needs}" version="1.0.0"/></requires>
  <extension point="{point}" locale="{locale}"{more}/>
  <extension point="kodi.addon.metadata"><platform>all</platform></extension>
</addon>
'''.encode()


HEAD = '# Kodi Media Center language file\nmsgid ""\nmsgstr ""\n"Language: xx\\n"\n"Content-Type: text/plain; charset=UTF-8\\n"\n'


def po(*entries, head=HEAD, end='\n'):
    return (head + ''.join(f'\n{note}msgctxt "#{n}"\nmsgid {e}\nmsgstr {t}\n' for n, e, t, note in entries)).replace('\n', end).encode()


A = (1, '"Yes"', '"Ja"', '#. a button\n#: xbmc/x.cpp\n')
B = (2, '"No"', '""', '#, fuzzy\n')
C = (10, '""\n"Two \\"lines\\"\\n"\n"here"', '""\n"Zwei \\"Zeilen\\"\\n"\n"hier"', '')
PNG = b'\x89PNG\r\n\x1a\n....'
INFO = b'<?xml version="1.0"?>\n<language locale="de"><regions/></language>\n'


def repository():
    out = {'README.md': b'x', '.github/workflows/ci.yml': b'x'}
    for code, strings in (('de_de', po(A, B, C)), ('sr_rs@latin', po(A, end='\r\n'))):
        for path, data in (('addon.xml', addon(code).replace(b'_RS@LATIN', b'_RS@latin')), ('icon.png', PNG),
                           ('resources/strings.po', strings), ('resources/langinfo.xml', INFO)):
            out[f'resource.language.{code}/{path}'] = data
    return out


def put(folder, files):
    for path, data in files.items():
        path = os.path.join(folder, path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(data)


def run(name, *args):
    done = subprocess.run([sys.executable, '-I', '-B', os.path.join(PACKAGE, name), *args], capture_output=True, text=True, timeout=30)
    return done.returncode, done.stdout, done.stderr


work = tempfile.mkdtemp(prefix='hades-languages-')
try:
    def build(change=None, count='2', link=None):
        '''The build with that repository. Returns what it exits with, what it says, and the files of the image.'''
        shutil.rmtree(work)
        files = repository()
        files.update(change or {})
        put(f'{work}/in', {p: d for p, d in files.items() if d is not None})
        if link:
            put(work, {'elsewhere.png': PNG})
            os.symlink(f'{work}/elsewhere.png', f'{work}/in/{link}')
        code, out, err = run('languages.py', f'{work}/in', f'{work}/out', count)
        have = {}
        for where, _, names in os.walk(f'{work}/out'):
            for name in names:
                path = os.path.join(where, name)
                have[os.path.relpath(path, f'{work}/out')] = open(path, 'rb').read()
        return code, out + err, have

    # ---- what goes into the image
    DE, RS = 'resource.language.de_de/', 'resource.language.sr_rs@latin/'
    code, said, have = build()
    check(code == 0 and sorted(have) == sorted(f + p for f in (DE, RS) for p in ('addon.xml', 'icon.png', 'resources/strings.po', 'resources/langinfo.xml')),
          f'the files of each language, and nothing else of the repository ({code}, {said[-200:]!r})')
    want = repository()
    check(all(have.get(f + p) == want[f + p] for f in (DE, RS) for p in ('addon.xml', 'icon.png', 'resources/langinfo.xml')), 'each as it comes')
    header = HEAD.split('\n', 1)[1].rstrip('\n')
    check(have.get(DE + 'resources/strings.po', b'').decode() == header + '\n\nmsgctxt "#1"\nmsgid "Yes"\nmsgstr "Ja"\n\n'
          'msgctxt "#10"\nmsgid ""\n"Two \\"lines\\"\\n"\n"here"\nmsgstr ""\n"Zwei \\"Zeilen\\"\\n"\n"hier"\n',
          'its translations byte for byte, without the notes of the translators nor the texts that nobody translated')
    check(have.get(RS + 'resources/strings.po', b'').decode() == header + '\n\nmsgctxt "#1"\nmsgid "Yes"\nmsgstr "Ja"\n', 'a file with the line ends of Windows')
    check(all(os.stat(f'{work}/out/{p}').st_mode & 0o777 == 0o644 for p in have), 'files that anybody reads and nobody runs')
    check('resource.language.de_de 11.0.5: 2 texts' in said and '2 languages: ' in said, 'what it did is in the log of the build')
    check(build({DE + 'resources/langinfo.xml': None})[0] == 0, 'a language without its langinfo.xml, as two come')

    # ---- what stops it
    for what, change, more in (
            ('a language that went missing', {}, {'count': '3'}),
            ('a file that is no text of a language', {DE + 'default.py': b'print(1)'}, {}),
            ('a folder that is none', {DE + 'resources/lib/x.py': b''}, {}),
            ('a link, even in the place of a file that goes there', {DE + 'icon.png': None}, {'link': DE + 'icon.png'}),
            ('a file that is not there', {DE + 'resources/strings.po': None}, {}),
            ('an icon that is no picture', {DE + 'icon.png': b'<svg/>'}, {}),
            ('a folder with another name', {'resource.language.de_de-x/addon.xml': b''}, {'count': '3'}),
            ('an add-on of another name', {DE + 'addon.xml': addon('de_de', own='resource.language.fr_fr')}, {}),
            ('a version that is none', {DE + 'addon.xml': addon('de_de', version='11; x')}, {}),
            ('one that runs', {DE + 'addon.xml': addon('de_de', point='xbmc.service')}, {}),
            ('one that runs besides', {DE + 'addon.xml': addon('de_de').replace(b'</addon>', b'<extension point="xbmc.service"/></addon>')}, {}),
            ('one with a program', {DE + 'addon.xml': addon('de_de', more=' library="x.py"')}, {}),
            ('one that needs another add-on', {DE + 'addon.xml': addon('de_de', needs='script.module.requests')}, {}),
            ('one of another language', {DE + 'addon.xml': addon('fr_fr', own='resource.language.de_de')}, {}),
            ('a document type', {DE + 'addon.xml': addon('de_de', top='<!DOCTYPE addon [<!ENTITY a "a">]>')}, {}),
            ('another XML file', {DE + 'resources/langinfo.xml': b'<window/>'}, {}),
            ('an entry that cannot be read', {DE + 'resources/strings.po': po(A, (3, '"x"', '"y', ''))}, {}),
            ('a number twice', {DE + 'resources/strings.po': po(A, A)}, {}),
            ('texts without a header', {DE + 'resources/strings.po': po(A, head='')}, {}),
            ('texts in another charset', {DE + 'resources/strings.po': po(A, head=HEAD.replace('UTF-8', 'latin1'))}, {}),
            ('bytes that are no text', {DE + 'resources/strings.po': po(A) + b'# \xff\n'}, {})):
        code, said, _ = build(change, **more)
        check(code == 1 and 'languages.py: ' in said and 'Traceback' not in said, f'it stops at {what}: {said.strip()[-90:]!r}')

    # ---- a newer commit
    def archive(name, files, commit, odd=None):
        with tarfile.open(f'{work}/{name}', 'w:gz') as tar:
            for path, data in files.items():
                member = tarfile.TarInfo(path if path.startswith('../') else f'repo-resources-{commit}/{path}')
                member.size = len(data)
                tar.addfile(member, io.BytesIO(data))
            if odd:
                member = tarfile.TarInfo(f'repo-resources-{commit}/{odd}')
                member.type, member.linkname = tarfile.SYMTYPE, '/etc/hostname'
                tar.addfile(member)
        return f'{work}/{name}'

    def newer(change=None, *args, odd=None, overlay=(5, '"Five"', '"Fünf"', '')):
        shutil.rmtree(work)
        D, E, F = (3, '"Play"', '"Spielen"', ''), (4, '"Stop"', '"Halt"', ''), (7, '"Old words"', '"Alte Worte"', '')
        five = (5, '"Five"', '"Cinq"', '')
        old, new = repository(), repository()
        old[DE + 'resources/strings.po'] = po(A, B, D, E, five, F, C)
        new[DE + 'resources/strings.po'] = po(A, B, (3, '"Play it"', '""', ''), E, C)
        new[DE + 'addon.xml'] = addon('de_de', version='11.0.6')
        new.update(change or {})
        put(work, {'k/addons/resource.language.en_gb/resources/strings.po':
                   po(*((n, e, '""', '') for n, e, _, _ in (A, B, D, E, five, (7, '"New words"', '', ''), C))),
                   'k/system/language-overlay/resource.language.de_de/strings.po': po(A, overlay, (66000, '"Ours"', '"Unser"', ''), head=HEAD)})
        code, out, err = run('update.py', archive('old.tar.gz', old, 'a' * 40),
                             archive('new.tar.gz', {p: d for p, d in new.items() if d is not None}, 'b' * 40, odd), f'{work}/k', *args)
        return code, out + err, open(f'{work}/k/system/language-overlay/resource.language.de_de/strings.po', encoding='utf-8').read()

    _, _, as_it_was = newer()
    code, said, now = newer()
    line = next((x for x in said.split('\n') if x.startswith('de_de')), '')
    check(code == 1 and line.endswith('WOULD TURN ENGLISH: 1 (#3)') and '11.0.5 -> 11.0.6' in line and now.count('msgctxt') == 3,
          f'a text that the newer one lost and this Kodi still has is said, and nothing is changed: {line!r}')
    check('5' not in line.split('#')[1] and '#7' not in line, 'not one that Hades has already, nor one that this Kodi says otherwise')
    code, said, now = newer(None, '--write')
    entries = now.split('\n\n')
    check(code == 0 and 'kept in the overlay: 1 (#3)' in said
          and 'msgctxt "#3"\nmsgid "Play"\nmsgstr "Spielen"' in entries and now.index('"#1"') < now.index('"#3"') < now.index('"#5"') < now.index('"#66000"')
          and now.replace('msgctxt "#3"\nmsgid "Play"\nmsgstr "Spielen"\n\n', '').split('msgctxt', 1)[1].count('msgctxt') == 2,
          'with --write its translation goes to the overlay, in its place, and the rest stays')
    check(f'PKG_VERSION="{"b" * 40}"' in said and f'PKG_SHA256="{hashlib.sha256(open(f"{work}/new.tar.gz", "rb").read()).hexdigest()}"' in said
          and 'languages: 2' in said, 'the lines of package.mk')
    said = newer({f'resource.language.fr_fr/{p}': d for p, d in (('addon.xml', addon('fr_fr')), ('icon.png', PNG), ('resources/strings.po', po(A)))}, '--write')
    check(said[0] == 1 and "came: ['resource.language.fr_fr']; gone: none" in said[1] and 'fr_fr' in said[1] and 'IT HAS NO langinfo.xml' in said[1],
          'one that came, without what Kodi needs to load it')
    said = newer({p: None for p in repository() if p.startswith(RS)}, '--write')[1]
    check("gone: ['resource.language.sr_rs@latin']" in said, 'one that is gone')
    for what, change, odd in (('a path out of its folder', {'../out.py': b''}, None),
                              ('a path that climbs', {DE + '../../../out.py': b''}, None),
                              ('a link', {}, 'x'), ('a program among the languages', {DE + 'default.py': b''}, None)):
        code, said, now = newer(change, '--write', odd=odd)
        check(code == 1 and ('update.py: ' in said) and 'Traceback' not in said and now.count('msgctxt') == 3, f'an archive with {what}: {said.strip()[-80:]!r}')
finally:
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(failed > 0)
