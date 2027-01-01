# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""bdlib.py: the whole of libbluray built for the host with the sanitizers, without a Java machine, for the tests here
that read discs made for them, and the changes that each of them must catch."""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
JOBS = min(8, os.cpu_count() or 1)

FLAGS = ['-std=gnu99', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-DHAVE_CONFIG_H=1',
         '-D_GNU_SOURCE', '-DHAVE_UNISTD_H=1', '-DHAVE_FCNTL_H=1', '-DHAVE_BDJ_REMOTE=1']
CONFIG = ''.join('#define %s %s\n' % x for x in [
    ('HAVE_PTHREAD_H', 1), ('HAVE_DLFCN_H', 1), ('HAVE_DIRENT_H', 1), ('HAVE_STRINGS_H', 1), ('HAVE_SYS_TIME_H', 1),
    ('HAVE_LIBUDFREAD', 1), ('HAVE_MNTENT_H', 1), ('VERSION', '"test"'), ('JDK_HOME', '""'), ('JAVA_ARCH', '"amd64"')])


class Library:
    """what: the name of the test, for what is said; tree and udf: libbluray and libudfread; work: a new folder"""

    def __init__(self, what, tree, udf, work):
        self.what, self.lib, self.work = what, tree / 'src/libbluray', work
        src, lib, obj = tree / 'src', self.lib, work / 'o'
        obj.mkdir(parents=True)
        (obj / 'config.h').write_text(CONFIG)
        version = (lib / 'bluray-version.h.in').read_text()
        for name, number in (('MAJOR', 1), ('MINOR', 0), ('MICRO', 0)):
            version = version.replace('@BLURAY_VERSION_%s@' % name, str(number))
        (obj / 'bluray-version.h').write_text(version)
        for header in ('file/filesystem.h', 'util/log_control.h'):
            (obj / Path(header).name).write_bytes((src / header).read_bytes())
        (obj / 'udfread').mkdir()
        for header in (udf / 'src').glob('*.h'):
            (obj / 'udfread' / header.name).write_bytes(header.read_bytes())
        self.include = [a for d in (tree, src, lib, lib / 'disc', tree / 'jni', tree / 'jni/linux', obj) for a in ('-I', d)]

        files = [f for d in ('.', 'bdj', 'bdj/native', 'bdnav', 'decoders', 'disc', 'hdmv', 'remote')
                 for f in sorted((lib / d).glob('*.c'))]
        files += [src / 'file' / (n + '.c') for n in
                  ('file', 'filesystem', 'dir_posix', 'dirs_xdg', 'dl_posix', 'file_posix', 'mount')]
        files += sorted((src / 'util').glob('*.c'))
        files += [udf / 'src' / n for n in ('udfread.c', 'ecma167.c', 'default_blockinput.c')]
        self.objects = [obj / ('%03d-%s.o' % (n, f.stem)) for n, f in enumerate(files)]
        self.where = {str(f.relative_to(lib)): n for n, f in enumerate(files) if f.is_relative_to(lib)}
        with ThreadPoolExecutor(JOBS) as pool:
            list(pool.map(self.compile, files, self.objects))

    def gcc(self, args):
        r = subprocess.run(['gcc', *FLAGS, *map(str, args)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode:
            sys.exit(self.what + ' not built: ' + next((x for x in r.stdout.splitlines() if 'error' in x), r.stdout[-300:]))

    def compile(self, source, out, near=()):
        self.gcc(['-w', *near, *self.include, '-c', source, '-o', out])
        return out

    def test(self, source):
        """the object of the test itself, with every warning an error"""
        out = self.work / 'o' / 'test.o'
        self.gcc(['-Wall', '-Wextra', '-Werror', *self.include, '-c', source, '-o', out])
        return out

    def link(self, name, test, changed=None):
        """the program; changed: the file of the library that is another, and its object"""
        objects = list(self.objects)
        if changed:
            objects[self.where[changed[0]]] = changed[1]
        out = self.work / name
        self.gcc([test, *objects, '-lpthread', '-ldl', '-o', out])
        return out

    def change(self, name, file, old, new):
        """the object of a file of the library with one change; None where that does not apply"""
        text = (self.lib / file).read_text()
        if text.count(old) != 1:
            return None
        source = self.work / (name + '.c')
        source.write_text(text.replace(old, new))
        return self.compile(source, self.work / (name + '.o'), ['-I', (self.lib / file).parent])
