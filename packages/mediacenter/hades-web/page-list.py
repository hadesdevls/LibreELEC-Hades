# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The list of the files of the page, for a client that takes them through the closed channel and not as a browser does
# (docs/phone-protocol.md): each one with its SHA-256, its size, and the size of what is given, which is gzip. Kodi reads
# it (App.h of xbmc/network/hadesweb), and takes no list that is not whole. The files are in the order of their names, so
# that the same page makes the same list. Nor is it made of a page that hades-web.c would not serve, for more than it reads.
#   page-list.py <folder of the page, packed already> <the list>
import hashlib
import os
import re
import sys
import zlib

MOST_FILES = 320  # App.h
MOST_BYTES = 4 * 1024 * 1024 - 1024
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sources/hades-web.c'), encoding='utf-8') as f:
    SERVED = {name: eval(value, {}) for name, value in re.findall(r'^#define (MOST_FILES|MOST_OF_THE_PAGE) ([0-9 *()]+)$', f.read(), re.M)}

folder, out = sys.argv[1:]
lines, whole = ['hades-page 1'], 0
for where, _, files in sorted(os.walk(folder)):
    for file in sorted(files):
        path = os.path.join(where, file)
        name = os.path.relpath(path, folder).replace(os.sep, '/')
        if name.endswith('.gz'):
            if not os.path.isfile(path[:-3]):
                sys.exit('page-list.py: %s is of no file' % name)
            continue
        with open(path, 'rb') as f:
            data = f.read()
        with open(path + '.gz', 'rb') as f:
            packed = f.read()
        if not re.fullmatch(r'(lang/)?(?!\.)[a-z0-9_@.-]{1,64}', name) or '.' not in name:
            sys.exit('page-list.py: %s has a name that no client is given' % name)
        if len(data) > MOST_BYTES or len(packed) > MOST_BYTES:
            sys.exit('page-list.py: %s is too long for one answer' % name)
        if zlib.decompress(packed, 31) != data:
            sys.exit('page-list.py: %s.gz is not that file' % name)
        whole += len(data) + len(packed)
        lines.append('%s %d %d %s' % (hashlib.sha256(data).hexdigest(), len(data), len(packed), name))
if not 1 < len(lines) <= MOST_FILES + 1:
    sys.exit('page-list.py: %d files' % (len(lines) - 1))
if 2 * (len(lines) - 1) > SERVED['MOST_FILES'] or whole > SERVED['MOST_OF_THE_PAGE']:
    sys.exit('page-list.py: %d files and %d bytes, packed ones too, are more than hades-web serves: %s' % (2 * (len(lines) - 1), whole, SERVED))
with open(out, 'w', encoding='ascii', newline='\n') as f:
    f.write('\n'.join(lines) + '\n')
