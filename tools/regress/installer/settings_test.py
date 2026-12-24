#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present LibreELEC Hades
#
# What the two installers leave for Hades, read by Hades: the copy of the settings (of the whole made-up storage of
# settings_tree.py, in blocks of 1 KiB and of 4 KiB) is the .tar that Python's tarfile writes of the same folder, and with a
# password it is opened by hades_copy.py of the settings add-on and by the command that its own text says; and what is
# answered for the first start (every language and every time zone that they offer among it) is what hades_setup.py reads.
# The lists of the installer for Windows (Setup.cs) and of the one for Linux are the same, and with the system tree of an
# image, that image has each time zone of them; the settings add-on has each language.
# usage: settings_test.py <the settings add-on: its folder with resources/> <work folder> <the installer for Linux> <Setup.cs>
#        [<system tree of an image>]
import gzip
import importlib.util
import os
import re
import shutil
import subprocess
import sys

ADDON, WORK, LINUX, SETUP = (os.path.abspath(x) for x in sys.argv[1:5])
IMAGE = sys.argv[5] if len(sys.argv) > 5 else ''
sys.dont_write_bytecode = True
sys.path[:0] = [os.path.join(ADDON, 'resources', 'lib'), os.path.dirname(os.path.abspath(__file__))]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


import hades_copy  # noqa: E402
import hades_setup  # noqa: E402
import settings_tree  # noqa: E402

spec = importlib.util.spec_from_file_location('installer', LINUX)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
shutil.rmtree(WORK, ignore_errors=True)
root, out = os.path.join(WORK, 'storage'), os.path.join(WORK, 'out')
os.makedirs(root)
os.mkdir(out)
settings_tree.make(root)
tar, count, total, _ = settings_tree.expected(root)
PASSWORD = 'ma\u00f1ana "llueve" = 1'

for block, size in ((1024, 10 << 20), (4096, 16 << 20)):
    path = os.path.join(WORK, 'image')
    settings_tree.image(root, path, block, size)
    with open(path, 'rb') as f:
        data = f.read()
    c = m.SettingsCopy(lambda at, n: data[at:at + n], size)
    check(b''.join(c.tar()) == tar and (c.count, c.bytes, c.left_out, c.put_away) == (count, total, True, True),
          f'blocks of {block} bytes: the .tar is the one of tarfile, byte for byte ({count} files, {total} bytes)')
    check(sum(n for _, n in m.answers_place(data)) == 4096, '... and the file for the answers is found')
c.save(out, PASSWORD)
made, back = c.where, os.path.join(WORK, 'back.tar.gz')
check(hades_copy.open_copy(made, back, PASSWORD) == hades_copy.OPENED and gzip.open(back).read() == tar,
      'with a password: Hades opens it, with the same .tar inside')
os.remove(back)
check(hades_copy.open_copy(made, back, PASSWORD + ' ') == hades_copy.WRONG and not os.path.exists(back), '... and with another one it does not')
with open(made, 'rb') as f:
    command = next(x for x in f.read(1024).decode('ascii').splitlines() if ' openssl ' in x)
# (the password by the environment, where the command asks for it)
command = command.replace('THIS_FILE', '"$FILE"').replace('settings.tar.gz', 'opened.tar.gz') + ' -pass env:P'
subprocess.run(['sh', '-c', command], cwd=WORK, env={**os.environ, 'FILE': made, 'P': PASSWORD}, check=True)
check(gzip.open(os.path.join(WORK, 'opened.tar.gz')).read() == tar, '... and so does the command that its own text says: ' + command[:60])

every = {'language': 'es_es', 'timezone': 'Europe/Madrid', 'name': 'salon', 'wifi-name': 'Casa \u00d1and\u00fa', 'wifi-key': 'una clave = "larga"',
         'sharing': 'on', 'sharing-key': 'Clave.de_casa-1'}
check(hades_setup.parse(m.answers_file(every)) == every and m.answers_file(every) == hades_setup.compose(every),
      'what is answered in the installer is what Hades reads at its first start')
codes, zones = [code for code, _ in m.LANGUAGES_OF_HADES], m.zones()
lost = [x for f, values in (('language', codes), ('timezone', zones)) for x in values if hades_setup.parse(m.answers_file({f: x})) != {f: x}]
check(not lost, f'... with each of its {len(codes)} languages and {len(zones)} time zones' + ''.join('; ' + x for x in lost))

with open(SETUP, encoding='utf-8') as f:
    source = f.read()


def pairs(name):
    return re.findall(r'\{ "([^"]+)", "([^"]+)" \}', re.search(name + r' =\s*\{(.*?)\n        \};', source, re.S)[1])


folded = ''.join(re.findall(r'"([^"]*)"', re.search(r'const string Folded =(.*?);\s*\n', source, re.S)[1]))
unfolded = sorted(f'{area}/{place}' for area, _, places in (x.partition(':') for x in folded.split(';')) for place in places.split())
check(pairs('Languages') == list(m.LANGUAGES_OF_HADES) and unfolded == sorted(zones) and dict(pairs('Older')) == m.OLDER_ZONES,
      f'the installer for Windows offers the same ones ({len(pairs("Languages"))} languages, {len(unfolded)} time zones)')
lost = [x for x in codes if not os.path.isfile(os.path.join(ADDON, 'resources', 'language', f'resource.language.{x}', 'strings.po'))]
check(not lost, 'the settings add-on, which takes no other, has each of those languages' + ''.join('; ' + x for x in lost))
if IMAGE:
    with open(os.path.join(IMAGE, 'usr/share/zoneinfo/tzdata.zi'), encoding='utf-8') as f:
        known = {x.split(' ')[1 if x[0] == 'Z' else 2].strip() for x in f if x[0] in 'ZL'}
    lost = sorted(set(zones) - known)
    check(not lost, '... and the image each of the time zones' + ''.join('; ' + x for x in lost))
shutil.rmtree(WORK)
print('ALL PASSED' if not fails else f'FAILED: {fails}')
sys.exit(1 if fails else 0)
