#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# A storage of Hades made up for the tests of "Copy the settings" of the two installers, and what a copy of it has to be:
# a folder with one of each thing that the copy treats in its own way, the ext4 that mke2fs makes of it, and the .tar that
# Python's tarfile writes of what is to be copied, which is named here by hand. Nothing of the installers is used.
#
# settings_tree.py <SettingsVectors.cs>: the same as fixed data for the self-test of the installer for Windows, which runs
# where there is no mke2fs.
# settings_tree.py small <file>: a smaller one, in the form in which the installer for Linux has it for its own self-test
# (SETTINGS_TEST_*). The whole one goes through that installer in settings_test.py.
'''A made-up storage of Hades, and the copy that it has to give.'''

import base64
import gzip
import hashlib
import io
import os
import stat
import subprocess
import sys
import tarfile
import tempfile

WHEN = 1765843200           # 2025-12-16 00:00:00 UTC
DOCKER = '.kodi/userdata/addon_data/service.system.docker/docker'
SLOT = b'hades-setup-slot 1\n'
LONG = '.kodi/addons/plugin.video.with-a-name-that-is-long/resources/lib/another-folder-inside/and-another-one-inside'
# what of the tree is not copied, whole (a folder with all that it has)
LEFT = ('videos', '.hades-setup', '.please_resize_me', '.kodi/addons/packages', '.kodi/addons/temp', '.kodi/temp',
        '.kodi/userdata/Thumbnails', '.kodi/userdata/Database/Textures13.db', '.kodi/userdata/Database/Textures13.db-wal', DOCKER,
        '.cache/hades-bdlive/buda.img', '.cache/hades-bdlive/buda', '.cache/hades-bdj/store', '.cache/hades-update', '.cache/pipe')
FILES = {
    '.please_resize_me': b'',
    '.hades-setup/answers': SLOT + b'\n' * (4096 - len(SLOT)),
    'videos/film.mkv': b'film' * 500,
    '.kodi/addons/packages/a.zip': b'zip' * 100,
    '.kodi/addons/temp/x': b'x',
    '.kodi/addons/packages.txt': b'a name that starts as one that is left out\n',
    '.kodi/addons/plugin.video.one/addon.xml': b'<addon id="plugin.video.one"/>\n',
    f'{LONG}/file.py': b'pass\n',
    '.kodi/temp/kodi.log': b'log\n' * 50,
    '.kodi/userdata/guisettings.xml': b'<settings/>\n' * 60,
    '.kodi/userdata/Database/Textures13.db': b'T' * 3000,
    '.kodi/userdata/Database/Textures13.db-wal': b'T' * 100,
    '.kodi/userdata/Database/Textures13.db.old': b'kept\n',
    '.kodi/userdata/Database/MyVideos131.db': b'SQLite format 3\0' + b'v' * 40000,
    '.kodi/userdata/Thumbnails/a/a1b2.jpg': b'jpg' * 1000,
    '.kodi/userdata/Pel\u00edcula \u00f1.xml': 'ma\u00f1ana\n'.encode(),
    '.kodi/userdata/addon_data/service.system.docker/settings.xml': b'<settings/>\n',
    f'{DOCKER}/overlay2/layer/file': b'layer\n',
    '.kodi/userdata/lines.txt': b''.join(b'%07d a line of a file that is longer than what is read at once\n' % i for i in range(20000)),
    '.kodi/userdata/none': b'',
    '.kodi/userdata/block': b'b' * 4096,
    '.config/autostart.sh': b'#!/bin/sh\n',
    '.config/system.d/one.service': b'[Unit]\n',
    '.config/later': b'after 2038\n',
    '.config/owner': b'of somebody else\n',
    '.cache/connman/wifi_made_up/settings': b'[wifi_made_up]\nPassphrase=made up\n',
    '.cache/hades-bdlive/buda.img': b'0' * 5000,
    '.cache/hades-bdlive/buda/x': b'x',
    '.cache/hades-bdlive/kept': b'k',
    '.cache/hades-bdj/store/x': b'x',
    '.cache/hades-update/state': b'x',
    '.ssh/authorized_keys': b'ssh-ed25519 AAAA made up\n',
}
FILES.update({f'.kodi/many/a file with a name of its own {i:03d}': b'%d\n' % i for i in range(260)})
LINKS = {'.kodi/addons/plugin.video.one/link': 'addon.xml', '.kodi/addons/plugin.video.one/nowhere': '/nowhere',
         '.config/long-link': '/storage/' + 'folder-of-a-link/' * 8 + 'end', '.config/sixty': 'x' * 60, '.config/fifty-nine': 'x' * 59}
EMPTY = ('.kodi/addons/plugin.video.one/empty', '.cache/empty')
MODES = {'.config/autostart.sh': 0o755, '.kodi/userdata/guisettings.xml': 0o600, '.ssh': 0o700, '.ssh/authorized_keys': 0o600,
         '.cache/empty': 0o1777, '.hades-setup': 0o700, '.hades-setup/answers': 0o600}
PIECES = '.kodi/pieces'     # a file of 40 pieces with nothing between them, and nothing at its end
KEPT = '.kodi/kept'         # a file with room that was kept for it and never written
BYTES = b'.kodi/userdata/caf\xe9'
OWNER = (70000, 70001)


def is_small(name):
    '''Whether it is in the smaller tree: not what is there for being big, nor for being many.'''
    return len(FILES.get(name, b'')) < 5000 and not name.startswith('.kodi/many/') and name != PIECES


def make(root, small=False):
    '''The tree, in the folder root.'''
    for name, data in FILES.items():
        if small and not is_small(name):
            continue
        path = os.path.join(root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(data)
    with open(os.path.join(os.fsencode(root), BYTES), 'wb') as f:
        f.write(b'a name that is not UTF-8\n')
    with open(os.path.join(root, KEPT), 'wb') as f:
        f.truncate(9000)
    if not small:
        with open(os.path.join(root, PIECES), 'wb') as f:
            for i in range(40):
                f.seek(i * 12288)
                f.write(bytes([65 + i % 26]) * 4096)
            f.truncate(40 * 12288 + 5000)
    for name in EMPTY:
        os.makedirs(os.path.join(root, name))
    for name, target in LINKS.items():
        os.symlink(target, os.path.join(root, name))
    os.link(os.path.join(root, '.config/system.d/one.service'), os.path.join(root, '.config/system.d/the-same.service'))
    os.mkfifo(os.path.join(root, '.cache/pipe'))
    for name, mode in MODES.items():
        os.chmod(os.path.join(root, name), mode)
    for folder, folders, files in os.walk(root, topdown=False):
        for name in files + folders:
            os.utime(os.path.join(folder, name), (WHEN, WHEN), follow_symlinks=False)
    os.utime(os.path.join(root, '.config/later'), (4102444800, 4102444800))
    os.utime(root, (WHEN, WHEN))


def image(root, path, block, size, uuid='5e1f0a3c-7d42-4b8e-9a61-2c3d4e5f6a7b'):
    '''The ext4 of the tree, as mke2fs makes the storage of an image, in the file path.'''
    with open(path, 'wb') as f:
        f.truncate(size)
    env = dict(os.environ, E2FSPROGS_FAKE_TIME=str(WHEN), LC_ALL='C', TZ='UTC')
    subprocess.run(['mke2fs', '-F', '-q', '-t', 'ext4', '-b', str(block), '-m', '0', '-U', uuid, '-E', f'hash_seed={uuid}',
                    '-d', root, path], check=True, env=env, capture_output=True)
    for command in (f'fallocate /{KEPT} 0 {8192 // block}', f'sif /.config/owner uid {OWNER[0]}', f'sif /.config/owner gid {OWNER[1]}',
                    # (mke2fs keeps no time after 2038: the low half, and the bits that say how many times 2^32 seconds more)
                    'sif /.config/later mtime @4102444800', 'sif /.config/later mtime_extra 1'):
        done = subprocess.run(['debugfs', '-w', '-R', command, path], check=True, env=env, capture_output=True, text=True)
        if len(done.stderr.splitlines()) > 1:
            raise OSError(done.stderr)
    subprocess.run(['e2fsck', '-fn', path], check=True, env=env, capture_output=True)


def expected(root):
    '''What the copy of the tree has to be: (the .tar, how many files it has, their bytes, the names in order).'''
    out, names, count, total = io.BytesIO(), [], 0, 0

    def walk(folder):
        nonlocal count, total
        for item in sorted(os.listdir(os.path.join(os.fsencode(root), os.fsencode(folder)))):
            name = f'{folder}/{os.fsdecode(item)}' if folder else os.fsdecode(item)
            if name in LEFT:
                continue
            path = os.path.join(root, name)
            st = os.lstat(path)
            if stat.S_ISDIR(st.st_mode) and os.listdir(path):
                walk(name)
                continue
            info = tarfile.TarInfo(f'storage/{name}')
            info.mode, info.mtime, info.uid, info.gid = stat.S_IMODE(st.st_mode), int(st.st_mtime), st.st_uid, st.st_gid
            if name == '.config/owner':
                info.uid, info.gid = OWNER
            data = None
            if stat.S_ISLNK(st.st_mode):
                info.type, info.linkname = tarfile.SYMTYPE, os.readlink(path)
            elif stat.S_ISDIR(st.st_mode):
                info.type = tarfile.DIRTYPE
            else:
                info.size, data = st.st_size, open(path, 'rb')
                count, total = count + 1, total + st.st_size
            tar.addfile(info, data)
            names.append(info.name)
            if data:
                data.close()

    with tarfile.open(fileobj=out, mode='w', format=tarfile.GNU_FORMAT) as tar:
        for top in ('.kodi', '.config', '.cache', '.ssh'):
            walk(top)
        mark = tarfile.TarInfo(f'needs-LibreELEC-Hades-2.1/storage/{DOCKER}')
        mark.type, mark.mode = tarfile.DIRTYPE, 0o700
        tar.addfile(mark)
    return out.getvalue(), count, total, names


def main(target):
    with tempfile.TemporaryDirectory() as work:
        root = os.path.join(work, 'storage')
        os.mkdir(root)
        make(root)
        tar, count, total, names = expected(root)
        lines = ['// LibreELEC Hades installer for Windows: the fixed data of the self-test of the copy of the settings and of what the first start finds',
                 '// answered. Written by tools/regress/installer/settings_tree.py, with mke2fs: a made-up storage of Hades (gzip, base64), with blocks of',
                 '// 1 KiB and of 4 KiB, and what the .tar of its settings has to be, as the module tarfile of Python writes it. Nothing in it is a secret.',
                 '// SPDX-License-Identifier: GPL-2.0-or-later', '', 'namespace Hades.Installer', '{', '    static class SettingsVectors', '    {']
        for name, block, size in (('Storage1k', 1024, 10 << 20), ('Storage4k', 4096, 16 << 20)):
            path = os.path.join(work, name)
            image(root, path, block, size)
            with open(path, 'rb') as f:
                packed = gzip.compress(f.read(), 9, mtime=0)
            lines.append(f'        public const string {name} = "{base64.b64encode(packed).decode()}";')
        lines += [f'        public const string TarSha256 = "{hashlib.sha256(tar).hexdigest()}";',
                  f'        public const int TarBytes = {len(tar)}, Files = {count}, Bytes = {total}, Entries = {len(names) + 1};', '    }', '}']
    with open(target, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'written {target}: {count} files, {total} bytes, a .tar of {len(tar)}')


def small(target):
    with tempfile.TemporaryDirectory() as work:
        root, path = os.path.join(work, 'storage'), os.path.join(work, 'image')
        os.mkdir(root)
        make(root, True)
        tar, count, total, _ = expected(root)
        image(root, path, 1024, 1 << 20)
        with open(path, 'rb') as f:
            text = base64.b64encode(gzip.compress(f.read(), 9, mtime=0)).decode()
    lines = [text[i:i + 116] for i in range(0, len(text), 116)]
    with open(target, 'w', encoding='ascii', newline='\n') as f:
        f.write('SETTINGS_TEST_STORAGE = (' + '\n                         '.join(repr(x) for x in lines) + ')\n')
        f.write(f"SETTINGS_TEST_TAR, SETTINGS_TEST_COUNT = '{hashlib.sha256(tar).hexdigest()}', ({count}, {total})\n")
    print(f'written {target}: {count} files, {total} bytes, a .tar of {len(tar)}, {len(text)} letters')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'small':
        small(sys.argv[2])
    elif len(sys.argv) == 2:
        main(sys.argv[1])
    else:
        sys.exit('usage: settings_tree.py <SettingsVectors.cs> | small <file>')
